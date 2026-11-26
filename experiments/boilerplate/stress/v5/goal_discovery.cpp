#include "goal_discovery.h"
#include "package_record.h"
#include "pinned_database.h"
#include "source_words.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

namespace unllm::native::experiment {
namespace {
using Texts = std::set<std::string>;
using Row = std::tuple<std::string, std::string, std::string>;
using Rows = std::set<Row>;

void require(bool valid, const char *message) {
  if (!valid) throw Unsupported(message);
}

Texts terms(const std::string &text) {
  const auto normalized = key(text);
  SourceWords words(normalized);
  Texts result;
  for (auto span : words.spans()) {
    auto token = words.text(span);
    auto unicode = icu::UnicodeString::fromUTF8(token);
    if (u_isalnum(unicode.char32At(0))) result.insert(token);
  }
  return result;
}

Texts facet(const Json &record, const char *name) {
  const auto values = record["facets"][name];
  require(values.null() || values.is_array(), "Expected an array of facet labels");
  Texts result;
  for (const auto &value : values.items()) {
    auto label = value.text();
    require(value.is_string() && label.size() <= 256 && !key(label).empty() &&
                label.find('\0') == std::string::npos,
            "Invalid facet label");
    result.insert(label);
  }
  return result;
}

std::string column(sqlite3_stmt *row, int index) {
  require(sqlite3_column_type(row, index) == SQLITE_TEXT, "Non-text projection value");
  const auto *bytes = reinterpret_cast<const char *>(sqlite3_column_text(row, index));
  return {bytes, std::size_t(sqlite3_column_bytes(row, index))};
}

Rows read_rows(sqlite3 *db, const char *sql) {
  const auto stmt = v5::prepare(db, sql);
  Rows result;
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW)
    require(result.emplace(column(stmt.get(), 0), column(stmt.get(), 1),
                           column(stmt.get(), 2)).second,
            "Repeated record in projection");
  require(rc == SQLITE_DONE, sqlite3_errmsg(db));
  return result;
}

struct Record {
  std::string provider, kind, id, level, description, digest;
  Texts applications;
  Json technical_path;
};

std::vector<Record> records(const std::filesystem::path &package,
                            const std::string &pin) {
  const auto manifest = v5::pinned_json(package / "manifest.json", pin);
  require(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
              manifest["status"].text() == "local staged review" &&
              manifest["contract_version"].text() == "unllm.brick-contract/1",
          "Expected a staged acquisition package");
  const auto files = manifest["files"], interfaces = manifest["interfaces"];
  const auto read = [&](const char *name) {
    return v5::pinned_json(package / name, required_text(files, name));
  };
  Rows expected_rows, expected_classes, expected_facets;
  Texts providers;
  std::vector<Record> result;
  auto load = [&](const Json &list, bool row) {
    require(list.is_array() && list.size() <= 50000, "Invalid contract inventory");
    for (const auto &record : list.items()) {
      auto provider = required_text(record, "provider_id");
      auto level = required_text(record["qualification"], "level");
      auto id = row ? required_text(record, "capability_id")
                    : required_text(record["interface"], "type");
      auto expected_schema = row ? "unllm.brick-contract/1" : "unllm.library-class/1";
      auto expected_level = row ? "ordinary-emission-tested" : "ordinary-header-tested";
      require(providers.insert(provider).second &&
                  record["schema"].text() == expected_schema && level == expected_level &&
                  (row || record["interface"]["kind"].text() == "library-class"),
              "Unexpected provider identity or qualification");
      (row ? expected_rows : expected_classes).emplace(provider, id, level);
      auto labels = facet(record, "application");
      for (const auto &label : labels)
        expected_facets.emplace(provider, "application", label);
      for (const auto &part : facet(record, "technical_hierarchy"))
        expected_facets.emplace(provider, "technical_hierarchy", part);
      result.push_back({provider, row ? "row" : "class", id, level,
                        required_text(record, "description"), digest(record), std::move(labels),
                        record["facets"]["technical_hierarchy"]});
    }
  };
  load(read("contracts.json"), true);
  const auto classes = interfaces["library_class"];
  if (interfaces.contains("library_class")) {
    require(classes["version"].text() == "unllm.library-class/1" &&
                classes["contracts"].text() == "class-contracts.json",
            "Unsupported class view");
    load(read("class-contracts.json"), false);
  }
  v5::PinnedDatabase database(package / "contracts.sqlite",
                             required_text(files, "contracts.sqlite"));
  auto *db = database.get();
  require(read_rows(db, "SELECT provider,capability,level FROM provider") == expected_rows,
          "Row identity or qualification projection differs");
  if (interfaces.contains("library_class"))
    require(read_rows(db, "SELECT provider,type,level FROM class_binding") == expected_classes,
            "Class identity or qualification projection differs");
  require(read_rows(db, "SELECT provider,name,value FROM facet WHERE name IN ('application','technical_hierarchy')") ==
              expected_facets,
          "Facet projection differs from canonical records");
  std::ranges::sort(result, {}, &Record::provider);
  return result;
}

using Feature = std::pair<std::string, std::string>;
struct Card {
  Texts labels;
  std::map<Feature, std::vector<const Record *>> members;
};

int limit_value(const Json &request, const char *name, int fallback, int minimum, int maximum) {
  if (!request.contains(name)) return fallback;
  const auto value = request[name];
  require(value.is_integer() && value.integer() >= minimum && value.integer() <= maximum,
          "Invalid category page bounds");
  return static_cast<int>(value.integer());
}

bool contains(const Texts &document, const Texts &query) {
  return std::includes(document.begin(), document.end(), query.begin(), query.end());
}

struct Match {
  const std::string &id;
  const Card &card;
  int rank;
  std::set<Feature> matching;
};

Json summarize(const Match &match) {
  auto card = Json::object(), labels = Json::array(), members = Json::array();
  auto row_count = 0, class_count = 0;
  for (const auto &label : match.card.labels) labels.push(Json::string(label));
  for (const auto &[feature, providers] : match.card.members) {
    if (feature.first == "row") ++row_count;
    else ++class_count;
    if (match.rank == 1 && !match.matching.contains(feature)) continue;
    if (members.size() >= 8) continue;
    auto member = Json::object(), evidence = Json::array();
    for (const auto *record : providers) {
      auto item = Json::object();
      item.set("provider_id", Json::string(record->provider));
      item.set("contract_digest", Json::string(record->digest));
      item.set("qualification", Json::string(record->level));
      item.set("description", Json::string(record->description));
      item.set("technical_path", record->technical_path);
      evidence.push(item);
    }
    member.set("kind", Json::string(feature.first));
    member.set("id", Json::string(feature.second));
    member.set("providers", evidence);
    members.push(member);
  }
  card.set("id", Json::string(match.id));
  card.set("label", labels.at(0));
  card.set("labels", labels);
  card.set("row_capabilities", Json::number(row_count));
  card.set("class_types", Json::number(class_count));
  card.set("members", members);
  const auto available = match.rank == 1 ? match.matching.size() : match.card.members.size();
  card.set("matching_members", Json::number(available));
  card.set("members_truncated", Json::boolean(members.size() < available));
  card.set("match", Json::string(match.rank == 3 ? "label_exact" : match.rank == 2
                         ? "label_terms" : match.rank == 1 ? "feature_terms" : "browse"));
  return card;
}
} // namespace

Json discover(const std::filesystem::path &package, const std::string &pin,
              const Json &selection) {
  fields_only(selection, {"query", "category_id", "offset", "limit"});
  const auto query_text = selection["query"].text();
  require(!selection.contains("query") ||
              (selection["query"].is_string() && query_text.size() <= 2048 &&
               query_text.find('\0') == std::string::npos),
          "Expected a bounded text query");
  const auto category = selection.contains("category_id")
                            ? required_text(selection, "category_id") : std::string{};
  const auto offset = limit_value(selection, "offset", 0, 0, 100000);
  const auto limit = limit_value(selection, "limit", 16, 1, 32);
  const auto query = terms(query_text);
  const auto query_key = key(query_text);
  const bool browse = query_key.empty();
  const auto all = records(package, pin);
  std::map<std::string, Card> cards;
  std::set<Feature> subjects;
  int unclassified = 0;
  for (const auto &record : all) {
    Feature subject{record.kind, record.id};
    subjects.insert(subject);
    if (record.applications.empty()) ++unclassified;
    Texts touched;
    for (const auto &label : record.applications) {
      auto id = "application/" + key(label);
      auto &card = cards[id];
      card.labels.insert(label);
      if (touched.insert(id).second) card.members[subject].push_back(&record);
    }
  }
  std::vector<Match> matches;
  for (const auto &[id, card] : cards) {
    if (!category.empty() && category != id) continue;
    if (browse) {
      matches.push_back({id, card, 0, {}});
      continue;
    }
    if (query.empty()) continue;
    if (id == "application/" + query_key) {
      matches.push_back({id, card, 3, {}});
      continue;
    }
    if (contains(terms(*card.labels.begin()), query)) {
      matches.push_back({id, card, 2, {}});
      continue;
    }
    Match match{id, card, 1, {}};
    for (const auto &[subject, providers] : card.members)
      for (const auto *record : providers) {
        auto name = record->id;
        std::replace(name.begin(), name.end(), '_', ' ');
        if (contains(terms(name + " " + record->description), query)) {
          match.matching.insert(subject);
          break;
        }
      }
    if (!match.matching.empty()) matches.push_back(std::move(match));
  }
  // stable_sort is unnecessary here: IDs are unique and break all score ties.
  std::vector<const Match *> order;
  for (const auto &match : matches) order.push_back(&match);
  std::ranges::sort(order, [](const Match *a, const Match *b) {
    return a->rank != b->rank ? a->rank > b->rank : a->id < b->id;
  });
  auto page = Json::array();
  for (auto i = std::size_t(offset); i < order.size() && page.size() < std::size_t(limit); ++i)
    page.push(summarize(*order[i]));
  auto report = Json::object();
  report.set("schema", Json::string("unllm.provisional-category-view/1"));
  report.set("generation_sha256", Json::string(pin));
  report.set("selection", selection);
  report.set("status", Json::string(!category.empty() && !cards.contains(category) ?
                                  "unknown_category" : order.empty() ? "no_match" : "listed"));
  report.set("provider_records", Json::number(all.size()));
  report.set("distinct_subjects", Json::number(subjects.size()));
  report.set("unclassified_provider_records", Json::number(unclassified));
  report.set("total_categories", Json::number(cards.size()));
  report.set("matching_categories", Json::number(order.size()));
  report.set("categories", page);
  report.set("alternative_paths", Json::parse(R"(["custom","not_sure"])"));
  report.set("application_feasibility", Json::string("unassessed"));
  report.set("catalog_question_links", Json::string("unassessed"));
  return report;
}
} // namespace unllm::native::experiment
