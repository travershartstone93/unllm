#include "goal_discovery.h"
#include "goal_citation_validation.h"
#include "input_record_claims.h"
#include "package_record.h"
#include "pinned_database.h"
#include "semantic_task.h"
#include "source_words.h"
#include "unllm/symbolic/sentences.h"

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
  Json technical_path, parameters, qualification;
  std::string binding, logical_id;
  Texts categories;
  std::string view, binding_pin, contract_pin;
  std::string semantic_ports;
};

Record decode_record(const Json &record, bool row) {
  const auto &interface = record["interface"];
  auto level = required_text(record["qualification"], "level");
  require(record["schema"].text() == (row ? "unllm.brick-contract/1" : "unllm.library-class/1") &&
              level == (row ? "ordinary-emission-tested" : "ordinary-header-tested") &&
              (row || interface["kind"].text() == "library-class"),
          "Unexpected provider identity or qualification");
  return {required_text(record, "provider_id"), row ? "row" : "class",
          row ? required_text(record, "capability_id") : required_text(interface, "type"),
          std::move(level), required_text(record, "description"), digest(record),
          facet(record, "application"), record["facets"]["technical_hierarchy"],
          interface["parameters"], record["qualification"], {}, {}, {}, {}, {}, {},
          interface["semantic_input"].text() + " " + interface["semantic_output"].text()};
}

struct Category {
  std::string label;
  Texts aliases;
};

struct Catalog {
  Json files;
  std::vector<Record> records;
  std::map<std::string, Category> categories;
  std::string category_parent;
};

void load_projected_categories(const std::filesystem::path &package,
                               const Json &interfaces, sqlite3 *db, Catalog &catalog) {
  const auto discovery = interfaces["category_discovery"];
  const auto qualified = interfaces["qualified_bindings"];
  require(discovery["version"].text() == "unllm.qualified-category-discovery/2" &&
              discovery["nodes"].text() == "category_node" &&
              discovery["aliases"].text() == "category_alias" &&
              discovery["membership"].text() == "category_membership" &&
              discovery["class_membership"].text() == "category_class_membership" &&
              interfaces["category_coverage"]["version"].text() == "unllm.qualified-category-coverage/1" &&
              interfaces["category_coverage"]["categories"].text() == "binding_category" &&
              interfaces["category_coverage"]["database"].text() == "contracts.sqlite" &&
              qualified["version"].text() == "unllm.qualified-row-bindings/1" &&
              qualified["records"].text() == "qualified-bindings.json",
          "Unsupported local category discovery interface");
  const auto read = [&](const std::string &name) {
    return v5::pinned_json(package / name, required_text(catalog.files, name));
  };
  const auto exact = read("qualified-bindings.json");
  const auto entries = exact["records"];
  require(exact["schema"].text() == qualified["version"].text() &&
              entries.is_array() && entries.size() <= 50000,
          "Invalid qualified row catalog");
  std::map<std::string, Json> by_logical;
  for (const auto &entry : entries.items())
    require(by_logical.emplace(required_text(entry["binding"], "logical_id"), entry).second,
            "Repeated qualified binding identity");

  auto &records = catalog.records;
  std::map<std::string, std::size_t> by_provider;
  for (std::size_t i = 0; i < records.size(); ++i)
    by_provider.emplace(records[i].provider, i);
  std::map<std::pair<std::string, std::string>, std::size_t> by_view;
  const auto stmt = v5::prepare(db, R"sql(
    SELECT b.view,b.logical_id,b.component_id,b.binding_id,b.capability,
           b.binding_sha256,b.contract_sha256,p.contract_hash
    FROM binding_category b
    LEFT JOIN provider p ON b.view='compatibility' AND b.component_id=p.provider
                         AND b.capability=p.capability
    ORDER BY b.view,b.logical_id
  )sql");
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    const auto view = column(stmt.get(), 0), logical = column(stmt.get(), 1);
    const auto provider = column(stmt.get(), 2), binding = column(stmt.get(), 3);
    const auto capability = column(stmt.get(), 4), contract_pin = column(stmt.get(), 6);
    auto index = records.size();
    if (view == "compatibility") {
      require(by_provider.contains(provider) && column(stmt.get(), 7) == contract_pin,
              "Compatibility category identity differs");
      index = by_provider.at(provider);
      require(records[index].binding.empty(), "Repeated compatibility category identity");
    } else {
      require(view == "opt-in" && by_logical.contains(logical) && logical.size() == 64 &&
                  logical.find_first_not_of("0123456789abcdef") == std::string::npos,
              "Unknown qualified category identity");
      const auto entry = by_logical.at(logical);
      const auto identity = entry["binding"], key = identity["key"];
      const auto name = "evidence/retained-bindings/" + logical + "/contract.json";
      require(entry["contract"].text() == name && identity["contract_sha256"].text() == contract_pin &&
                  required_text(catalog.files, name) == contract_pin &&
                  identity["binding_sha256"].text() == column(stmt.get(), 5) &&
                  key["component_id"].text() == provider && key["binding_id"].text() == binding,
              "Qualified category identity differs");
      records.push_back(decode_record(read(name), true));
      by_logical.erase(logical);
    }
    auto &record = records[index];
    require(record.kind == "row" && record.provider == provider && record.id == capability &&
                !binding.empty() && by_view.emplace(std::pair{view, logical}, index).second,
            "Category row differs from the qualified contract");
    record.binding = binding;
    record.logical_id = logical;
    record.view = view;
    record.binding_pin = column(stmt.get(), 5);
    record.contract_pin = contract_pin;
  }
  require(rc == SQLITE_DONE && by_logical.empty(), "Incomplete row category projection");

  for (const auto &[id, label, unused] : read_rows(db, "SELECT id,label,'' FROM category_node"))
    require(catalog.categories.emplace(id, Category{label, {label}}).second,
            "Repeated category identity");
  require(!catalog.categories.empty(), "Empty local category projection");
  for (const auto &[id, alias, unused] : read_rows(db, "SELECT category,alias,'' FROM category_alias"))
    catalog.categories.at(id).aliases.insert(alias);
  for (const auto &[category, view, logical] :
       read_rows(db, "SELECT category,view,logical_id FROM category_membership")) {
    require(catalog.categories.contains(category) && by_view.contains({view, logical}),
            "Unbound row category membership");
    records[by_view.at({view, logical})].categories.insert(category);
  }
  for (const auto &[category, provider, type] : read_rows(db, R"sql(
    SELECT m.category,m.provider,c.type FROM category_class_membership m
    LEFT JOIN class_binding c ON c.provider=m.provider AND c.type=m.cpp_type
                              AND c.contract_hash=m.contract_sha256
  )sql")) {
    require(catalog.categories.contains(category) && by_provider.contains(provider),
            "Unbound class category membership");
    auto &record = records[by_provider.at(provider)];
    require(record.kind == "class" && record.id == type, "Class category identity differs");
    record.categories.insert(category);
  }
  for (const auto &record : records)
    require(!record.categories.empty(), "Missing qualified category membership");
}

Catalog records(const std::filesystem::path &package, const std::string &pin,
                const CatalogClaimRequest *claim_request) {
  const auto manifest = v5::pinned_json(package / "manifest.json", pin);
  const bool additive = manifest["status"].text() == "local additive staged review";
  const bool claim_trial = manifest["status"].text() == v5::input_claim_trial_status && claim_request;
  require(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
              (additive || claim_trial || manifest["status"].text() == "local staged review") &&
              manifest["contract_version"].text() == "unllm.brick-contract/1",
          "Expected a staged acquisition package");
  const auto files = manifest["files"], interfaces = manifest["interfaces"];
  Rows expected_rows, expected_classes, expected_facets;
  Texts providers;
  Catalog result{files, {}, {}, {}};
  if (claim_request) {
    const auto review = v5::input_claim_review(claim_request->path, claim_request->pin);
    require(claim_trial && pin == review.build_catalog_pin, "Expected the authorized claim catalog");
    auto inherited = v5::input_claim_parent_projection(package, manifest, review);
    // Restrict the browser to the reviewed projection. Detached reader
    // qualification members are for construction and cannot supply browse evidence.
    for (const auto &[name, hash] : inherited["files"].members())
      require(files[name].text() == hash.text(), "Claim catalog changes an inherited file pin");
    inherited.set("files", files);
    require(canonical(inherited) == canonical(manifest), "Claim catalog changes its parent interfaces");
    (void)v5::pinned_input_claim_review(package, files, review);
    const auto parent_file = required_text(interfaces["input_record_claims"], "parent_manifest");
    result.files = v5::pinned_json(package / parent_file, review.parent_pin)["files"];
    result.category_parent = review.parent_pin;
  }
  const auto read = [&](const char *name) {
    return v5::pinned_json(package / name, required_text(result.files, name));
  };
  auto load = [&](const Json &list, bool row) {
    require(list.is_array() && list.size() <= 50000, "Invalid contract inventory");
    for (const auto &record : list.items()) {
      auto decoded = decode_record(record, row);
      require(providers.insert(decoded.provider).second, "Unexpected provider identity or qualification");
      (row ? expected_rows : expected_classes).emplace(decoded.provider, decoded.id, decoded.level);
      for (const auto &label : decoded.applications)
        expected_facets.emplace(decoded.provider, "application", label);
      for (const auto &part : facet(record, "technical_hierarchy"))
        expected_facets.emplace(decoded.provider, "technical_hierarchy", part);
      result.records.push_back(std::move(decoded));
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
                             required_text(result.files, "contracts.sqlite"));
  auto *db = database.get();
  require(read_rows(db, "SELECT provider,capability,level FROM provider") == expected_rows,
          "Row identity or qualification projection differs");
  if (interfaces.contains("library_class"))
    require(read_rows(db, "SELECT provider,type,level FROM class_binding") == expected_classes,
            "Class identity or qualification projection differs");
  require(read_rows(db, "SELECT provider,name,value FROM facet WHERE name IN ('application','technical_hierarchy')") ==
              expected_facets,
          "Facet projection differs from canonical records");
  if (additive || claim_trial) load_projected_categories(package, interfaces, db, result);
  std::ranges::stable_sort(result.records, {}, &Record::provider);
  return result;
}

using Links = std::map<std::string, Json>;

Links reviewed_links(const std::filesystem::path &package, const std::string &generation,
                     const Catalog &catalog, const FeatureLinkRequest &input) {
  const auto doc = v5::pinned_json(input.path, input.pin);
  fields_only(doc, {"schema", "generation_sha256", "question_registry_sha256", "links"});
  require(doc["schema"].text() == "unllm.feature-links/1" &&
              doc["generation_sha256"].text() == generation &&
              doc["question_registry_sha256"].text() == input.registry_sha256,
          "Feature links belong to a different generation or question registry");
  const auto entries = doc["links"];
  require(entries.is_array() && entries.size() <= catalog.records.size(),
          "Invalid feature link inventory");
  std::map<std::string, const Record *> by_provider;
  for (const auto &record : catalog.records) by_provider.emplace(record.provider, &record);
  std::map<std::string, Json> questions;
  for (const auto &question : input.registry["questions"].items())
    questions.emplace(required_text(question, "id"), question);
  v5::PinnedEvidence evidence(package, catalog.files);
  Links links;
  for (auto link : entries.items()) {
    fields_only(link, {"provider_id", "capability_id", "contract_digest", "question_id",
                       "descriptor_sha256", "path", "parameter_type", "evidence"});
    const auto provider = required_text(link, "provider_id");
    auto found = by_provider.find(provider);
    require(found != by_provider.end(), "Feature link has no qualified provider");
    const auto &record = *found->second;
    require(record.kind == "row" && link["capability_id"].text() == record.id &&
                link["contract_digest"].text() == record.digest,
            "Feature link differs from the exact provider contract");
    const auto question_id = required_text(link, "question_id");
    auto q = questions.find(question_id);
    require(q != questions.end() && link["descriptor_sha256"].text() == digest(q->second),
            "Feature link differs from the exact question descriptor");
    const auto &question = q->second;
    const auto path = link["path"];
    const auto profile = question["profile"];
    require(profile.size() == 1 && profile["outcome"].text() == record.id &&
                path.is_array() && path.size() == 2 && path.at(0).text() == "parameters" &&
                path.at(1).is_string() && canonical(path) == canonical(question["path"]) &&
                link["parameter_type"].text() == "text" &&
                question["answer"]["type"].text() == "text" &&
                record.parameters[path.at(1).text()].text() == "text",
            "Feature link is outside the reviewed role-parameter scope");
    const auto refs = link["evidence"];
    fields_only(refs, {"independent", "integration"});
    for (const auto *role : {"independent", "integration"}) {
      const auto ref = required_text(refs, role);
      require(ref == required_text(record.qualification, role),
              "Feature evidence differs from the provider qualification");
      evidence.check_reference(ref);
    }
    const auto pending = input.guidance["question"];
    link.set("status", Json::string("reviewed"));
    link.set("draft_question_matches", Json::boolean(
        input.guidance["status"].text() == "question" &&
        pending["descriptor"]["id"].text() == question_id &&
        pending["descriptor_sha256"].text() == link["descriptor_sha256"].text()));
    require(links.emplace(provider, link).second, "Repeated feature link for provider");
  }
  return links;
}

using Feature = std::pair<std::string, std::string>;

bool local_name(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find_first_of("/\\") == std::string::npos && name.find('\0') == std::string::npos;
}

struct CategoryQuestions {
  std::string scope;
  std::map<std::string, Texts> questions;
};

CategoryQuestions reviewed_category_questions(const std::filesystem::path &package,
    const std::string &generation, const Catalog &catalog, const CategoryQuestionRequest &input) {
  const auto doc = v5::pinned_json(input.path, input.pin);
  fields_only(doc, {"schema", "generation_sha256", "question_registry_sha256", "links", "review"});
  require(doc["schema"].text() == "unllm.category-question-links/1" &&
              doc["generation_sha256"].text() == generation &&
              doc["question_registry_sha256"].text() == input.registry_sha256,
          "Category questions belong to a different generation or question registry");
  require(!catalog.categories.empty(), "Category questions require the qualified category projection");
  const auto entries = doc["links"], review_pin = doc["review"];
  require(entries.is_array() && entries.size() <= 256, "Invalid category question inventory");
  fields_only(review_pin, {"file", "sha256"});
  const auto file = required_text(review_pin, "file");
  require(local_name(file), "Invalid category question review filename");
  const auto review = v5::pinned_json(input.path.parent_path() / file, required_text(review_pin, "sha256"));
  fields_only(review, {"schema", "generation_sha256", "question_registry_sha256", "scope", "findings"});
  const auto scope = required_text(review, "scope");
  const auto findings = review["findings"];
  require(review["schema"].text() == "unllm.category-question-review/1" &&
              review["generation_sha256"].text() == generation &&
              review["question_registry_sha256"].text() == input.registry_sha256 &&
              (scope == "catalog-review" || scope == "consumer-fixture") &&
              findings.is_array() && findings.size() == entries.size(),
          "Category question review does not cover this generation and registry");
  Texts reviewed;
  for (const auto &finding : findings.items()) {
    fields_only(finding, {"link_sha256", "rationale"});
    required_text(finding, "rationale");
    require(reviewed.insert(required_text(finding, "link_sha256")).second,
            "Repeated category question review finding");
  }

  std::map<std::string, Json> questions;
  for (const auto &question : input.registry["questions"].items())
    require(questions.emplace(required_text(question, "id"), question).second,
            "Repeated question descriptor");
  v5::PinnedEvidence evidence(package, catalog.files);
  CategoryQuestions result{scope, {}};
  for (const auto &link : entries.items()) {
    fields_only(link, {"category_id", "question_id", "descriptor_sha256", "member", "evidence"});
    const auto category = required_text(link, "category_id"), question = required_text(link, "question_id");
    const auto member = link["member"];
    fields_only(member, {"view", "provider_id", "binding_id", "logical_id", "binding_sha256", "contract_sha256"});
    const auto row = std::ranges::find_if(catalog.records, [&](const auto &record) {
      return record.view == member["view"].text() && record.logical_id == member["logical_id"].text() &&
             record.provider == member["provider_id"].text() && record.binding == member["binding_id"].text();
    });
    require(category.starts_with("application/") && row != catalog.records.end() &&
                row->kind == "row" && !row->binding.empty() && row->categories.contains(category) &&
                required_text(member, "binding_sha256") == row->binding_pin &&
                required_text(member, "contract_sha256") == row->contract_pin,
            "Category question differs from the exact qualified application member");
    const auto q = questions.find(question);
    require(q != questions.end() && q->second["profile"]["version"].text() == v5::semantic_task_schema &&
                required_text(link, "descriptor_sha256") == digest(q->second),
            "Category question differs from the exact Guided file descriptor");
    require(reviewed.erase(digest(link)) == 1, "Category question has no matching review finding");

    const auto refs = link["evidence"];
    fields_only(refs, {"independent", "integration"});
    for (const auto *role : {"independent", "integration"}) {
      const auto ref = required_text(refs, role);
      require(ref == required_text(row->qualification, role),
              "Category question evidence differs from the member qualification");
      if (row->view == "compatibility") {
        evidence.check_reference(ref);
      } else {
        const auto hash = ref.find('#');
        const auto name = ref.substr(0, hash);
        require(local_name(name), "Invalid detached qualification filename");
        const auto path = "evidence/retained-bindings/" + row->logical_id + "/" + name;
        const auto bytes = read_file(package / path, 64 * 1024 * 1024);
        require(sha256(bytes) == required_text(catalog.files, path) &&
                    (hash == std::string::npos || Json::parse(bytes).contains(ref.substr(hash + 1))),
                "Detached qualification evidence differs");
      }
    }
    result.questions[category].insert(question);
  }
  return result;
}

struct Card {
  Texts labels, aliases;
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

Texts ranking_terms(std::string text) {
  std::replace(text.begin(), text.end(), '_', ' ');
  // Ignore function words and fold common English endings. Keep the manual
  // search tokenizer unchanged.
  static const Texts stop{
      "a", "an", "and", "are", "as", "at", "be", "by", "for", "from", "in",
      "is", "it", "of", "on", "or", "that", "the", "this", "to", "was",
      "will", "with", "all", "both", "each", "one", "can", "have", "using"};
  Texts result;
  for (auto term : terms(text)) {
    if (stop.contains(term) || term.find_first_not_of("0123456789") == std::string::npos)
      continue;
    if (term.size() >= 5 && term.ends_with("ies"))
      term.replace(term.size() - 3, 3, "y");
    else if (term.size() >= 6 && term.ends_with("ing"))
      term.resize(term.size() - 3);
    else if (term.size() >= 4 && term.ends_with('s') && !term.ends_with("ss"))
      term.pop_back();
    result.insert(term);
  }
  return result;
}

std::size_t overlap(const Texts &first, const Texts &second) {
  return std::ranges::count_if(first, [&](const auto &word) { return second.contains(word); });
}

struct RequestMatch {
  Match card;
  std::tuple<bool, std::size_t, std::size_t, std::size_t, std::size_t> relevance;
  const Record *member;
  SourceSpan member_span;
};

std::vector<RequestMatch> rank_request(const std::map<std::string, Card> &cards,
                                       const std::string &request) {
  const auto query = ranking_terms(request);
  std::vector<RequestMatch> results;
  if (query.empty()) return results;
  std::vector<std::pair<SourceSpan, Texts>> clauses;
  std::size_t begin = 0;
  for (const auto end : sentence_ends(request)) {
    auto words = ranking_terms(request.substr(begin, end - begin));
    if (!words.empty()) clauses.emplace_back(SourceSpan{begin, end}, std::move(words));
    begin = end;
  }
  struct Signals {
    std::pair<std::size_t, std::size_t> counts;
    SourceSpan span{};
  };
  std::map<const Record *, Signals> similarities;
  for (const auto &[id, card] : cards) {
    if (!id.starts_with("application/")) continue;
    std::size_t label_terms = 0;
    bool label_match = false;
    const auto aliases = card.aliases.empty() ? card.labels : card.aliases;
    for (const auto &alias : aliases) {
      const auto words = ranking_terms(alias);
      const auto hits = overlap(words, query);
      label_terms = std::max(label_terms, hits);
      label_match |= hits >= 2 && hits == words.size();
    }
    // A qualified member must get its name and corroborating terms from one
    // request clause. Clause boundaries follow the existing sentence splitter.
    Match match{id, card, 1, {}};
    Signals best;
    const Record *member = nullptr;
    for (const auto &[feature, providers] : card.members) {
      for (const auto *record : providers) {
        if (!similarities.contains(record)) {
          const auto name = ranking_terms(record->id);
          auto evidence = ranking_terms(record->description + " " + record->semantic_ports);
          for (const auto &term : name) evidence.erase(term);
          Signals signal;
          for (const auto &[span, words] : clauses) {
            const auto counts = std::pair{overlap(name, words), overlap(evidence, words)};
            if (counts > signal.counts) signal = {counts, span};
          }
          similarities.emplace(record, signal);
        }
        const auto &signal = similarities.at(record);
        const auto [name, evidence] = signal.counts;
        if (name < 2 && (name != 1 || evidence < 2)) continue;
        if (signal.counts > best.counts) {
          best = signal;
          member = record;
        }
        match.matching.insert(feature);
      }
    }
    if (!label_match && match.matching.empty()) continue;
    if (match.matching.empty()) match.rank = 2;
    const auto support = match.matching.size();
    results.push_back({std::move(match),
                        {label_match, best.counts.first, label_terms, best.counts.second, support},
                        member, best.span});
  }
  return results;
}

Json summarize(const Match &match, const Links *links) {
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
      if (!record->binding.empty()) {
        item.set("binding_id", Json::string(record->binding));
        item.set("logical_id", Json::string(record->logical_id));
      }
      if (links) {
        auto found = links->find(record->provider);
        item.set("feature_link", found == links->end() ||
                                    found->second["contract_digest"].text() != record->digest
                                    ? Json::parse(R"({"status":"unassessed"})") : found->second);
      }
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
              const Json &selection, const FeatureLinkRequest *link_request,
              const CategoryQuestionRequest *category_request, const CatalogClaimRequest *claim_request) {
  fields_only(selection, {"query", "category_id", "offset", "limit", "request"});
  const auto ranked = selection.contains("request");
  const auto request = selection["request"].text();
  require(!ranked || (selection["request"].is_string() && !request.empty() &&
              request.size() <= goal_request_byte_limit && request.find('\0') == std::string::npos &&
              !selection.contains("query") && !selection.contains("category_id")),
          "Expected one bounded request for category suggestions");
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
  const auto catalog = records(package, pin, claim_request);
  const auto &all = catalog.records;
  Links links;
  const char *link_status = "unassessed";
  std::string link_error;
  if (link_request) {
    try {
      links = reviewed_links(package, pin, catalog, *link_request);
      if (!links.empty()) link_status = "reviewed";
    } catch (const std::runtime_error &error) {
      link_status = "quarantined";
      link_error = error.what();
    }
  }
  CategoryQuestions category_questions;
  std::string category_error;
  if (category_request) {
    try {
      const auto &generation = catalog.category_parent.empty() ? pin : catalog.category_parent;
      category_questions = reviewed_category_questions(package, generation, catalog, *category_request);
    } catch (const std::exception &error) {
      category_error = error.what();
    }
  }
  std::map<std::string, Card> cards;
  std::set<Feature> subjects;
  int unclassified = 0;
  for (const auto &record : all) {
    Feature subject{record.kind, record.id};
    subjects.insert(subject);
    if (!catalog.categories.empty()) {
      for (const auto &id : record.categories) {
        const auto &category = catalog.categories.at(id);
        auto &card = cards[id];
        card.labels.insert(category.label);
        card.aliases = category.aliases;
        card.members[subject].push_back(&record);
      }
      continue;
    }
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
  if (!ranked) for (const auto &[id, card] : cards) {
    if (!category.empty() && category != id) continue;
    if (browse) {
      matches.push_back({id, card, 0, {}});
      continue;
    }
    if (query.empty()) continue;
    if (id == "application/" + query_key ||
        std::ranges::any_of(card.aliases, [&](const auto &alias) { return key(alias) == query_key; })) {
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
  const auto request_matches = ranked ? rank_request(cards, request) : std::vector<RequestMatch>{};
  std::vector<const RequestMatch *> ranked_order;
  for (const auto &match : request_matches) ranked_order.push_back(&match);
  std::ranges::sort(ranked_order, [](const RequestMatch *a, const RequestMatch *b) {
    return a->relevance != b->relevance ? a->relevance > b->relevance : a->card.id < b->card.id;
  });
  for (const auto *match : ranked_order) order.push_back(&match->card);
  auto page = Json::array();
  for (auto i = std::size_t(offset); i < order.size() && page.size() < std::size_t(limit); ++i) {
    const auto &match = *order[i];
    auto card = summarize(match, link_request ? &links : nullptr);
    if (ranked) {
      const auto &ranked_match = *ranked_order.at(i);
      if (const auto *member = ranked_match.member) {
        const auto span = ranked_match.member_span;
        auto evidence = Json::object();
        evidence.set("provider_id", Json::string(member->provider));
        evidence.set("binding_id", Json::string(member->binding));
        evidence.set("logical_id", Json::string(member->logical_id));
        evidence.set("byte_begin", Json::number(span.begin));
        evidence.set("byte_end", Json::number(span.end));
        evidence.set("quote", Json::string(request.substr(span.begin, span.end - span.begin)));
        card.set("qualified_member_match", evidence);
      }
    }
    if (!category_questions.scope.empty() && match.id.starts_with("application/")) {
      auto ids = Json::array();
      if (const auto found = category_questions.questions.find(match.id);
          found != category_questions.questions.end())
        for (const auto &id : found->second) ids.push(Json::string(id));
      card.set("reviewed_questions", ids);
    }
    page.push(card);
  }
  auto report = Json::object();
  report.set("schema", Json::string("unllm.provisional-category-view/1"));
  report.set("generation_sha256", Json::string(pin));
  if (!catalog.category_parent.empty())
    report.set("category_parent_sha256", Json::string(catalog.category_parent));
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
  report.set("catalog_question_links", Json::string(link_status));
  if (link_request) {
    report.set("feature_links_sha256", Json::string(link_request->pin));
    if (!link_error.empty()) report.set("feature_links_diagnostic", Json::string(link_error));
  }
  if (category_request) {
    report.set("category_question_scope", Json::string(category_questions.scope));
    if (!category_error.empty()) report.set("category_question_diagnostic", Json::string(category_error));
  }
  return report;
}
} // namespace unllm::native::experiment
