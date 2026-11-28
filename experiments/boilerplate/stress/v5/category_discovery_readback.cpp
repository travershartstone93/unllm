#include "category_discovery_readback.h"
#include "package_record.h"
#include "pinned_database.h"
#include "projection_readback.h"
#include <algorithm>
#include <iterator>
#include <map>
#include <sstream>

namespace v5 {
namespace {
class MembershipMismatch : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

void require_membership(bool same, const std::string &location) {
  if (!same) throw MembershipMismatch(location);
}

std::string join(Args const &row, char delimiter) {
  std::string result;
  for (size_t i = 0; i < row.size(); ++i) {
    if (i) result += delimiter;
    result += row[i];
  }
  return result;
}

Args split(const std::string &line, char delimiter) {
  Args fields;
  std::istringstream input(line);
  for (std::string field; std::getline(input, field, delimiter);) fields.push_back(field);
  return fields;
}

std::string slug(const std::string &label) {
  std::string words = label;
  for (auto &c : words) {
    if (c == '-' || c == '_') c = ' ';
    else if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    check(c == ' ' || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'), "Unsupported category label: " + label);
  }
  std::istringstream input(words);
  return join(Args(std::istream_iterator<std::string>(input), std::istream_iterator<std::string>()), '_');
}

std::string cell(sqlite3_stmt *stmt, int column) {
  const auto text = reinterpret_cast<const char *>(sqlite3_column_text(stmt, column));
  check(text != nullptr, "Missing category projection value");
  return std::string(text, sqlite3_column_bytes(stmt, column));
}

void compare_query(sqlite3 *db, const char *query, const CategoryRows &expected, const std::string &label) {
  auto stmt = prepare(db, query);
  CategoryRows actual;
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    Args values;
    for (int i = 0; i < sqlite3_column_count(stmt.get()); ++i) values.push_back(cell(stmt.get(), i));
    require_membership(actual.insert(std::move(values)).second, label + " duplicate");
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(db));
  require_membership(actual == expected, label);
}

CategoryRows read_relation(const fs::path &path) {
  std::istringstream input(read_file(path, 2 * 1024 * 1024));
  CategoryRows data;
  for (std::string line; std::getline(input, line);)
    require_membership(data.insert(split(line, '\t')).second, "Duplicate Soufflé row: " + path.filename().string());
  return data;
}

struct Graph {
  CategoryRows nodes, aliases, edges, ancestors, direct, direct_full, members;
  std::map<Args, std::string> title_by_id;
};

struct Member {
  Args key;
  std::string title, binding_pin, contract_pin, family;
};

Graph derive(const std::vector<Member> &providers, const CategoryRows &facets, const Json &vocabulary) {
  std::map<Args, std::map<std::string, Args>> classifications;
  for (const auto &f : facets)
    if (f[2] == "technical_hierarchy" || f[2] == "application")
      classifications[{f[0], f[1]}][f[2]].push_back(f[3]);

  Graph graph;
  std::map<std::string, std::set<std::string>> parents;
  std::map<std::string, std::string> declared;
  auto node = [&](const std::string &id, const std::string &label) {
    const auto [at, added] = declared.emplace(id, label);
    check(at->second == label, "Conflicting category label: " + id);
    if (added) {
      graph.nodes.insert({id, label});
      auto display = slug(label);
      std::replace(display.begin(), display.end(), '_', ' ');
      graph.aliases.insert({label, id});
      graph.aliases.insert({display, id});
    }
  };
  for (const auto &[key, title, binding_pin, contract_pin, primary] : providers) {
    check(graph.title_by_id.emplace(key, title).second && vocabulary.contains(primary), "Unbound category identity");
    const auto root = "technical/" + primary;
    node(root, primary);
    std::set<std::string> direct;
    for (const auto &label : classifications[key]["technical_hierarchy"]) {
      if (label == primary) continue;
      const bool family = vocabulary.contains(label);
      const auto path = family ? "technical/" + label : root + "/" + slug(label);
      node(path, label);
      direct.insert(path);
      if (!family) parents[path].insert(root);
    }
    const bool has_child = std::ranges::any_of(direct, [&](const auto &path) { return path.starts_with(root + "/"); });
    if (!has_child) direct.insert(root);
    for (const auto &label : classifications[key]["application"]) {
      const auto path = "application/" + slug(label);
      node(path, label);
      direct.insert(path);
    }
    for (const auto &category : direct) {
      graph.direct.insert({category, key[0], key[1]});
      graph.direct_full.insert({category, key[0], key[1], binding_pin, contract_pin});
    }
  }

  std::map<std::string, std::set<std::string>> closure;
  for (const auto &[child, next] : parents) {
    for (const auto &parent : next) graph.edges.insert({child, parent});
    Args frontier(next.begin(), next.end());
    auto &visited = closure[child];
    while (!frontier.empty()) {
      const auto head = std::move(frontier.back());
      frontier.pop_back();
      check(head != child, "Cycle in category declarations");
      if (!visited.insert(head).second) continue;
      const auto it = parents.find(head);
      if (it != parents.end()) frontier.insert(frontier.end(), it->second.begin(), it->second.end());
    }
    for (const auto &ancestor : visited) graph.ancestors.insert({child, ancestor});
  }
  graph.members = graph.direct_full;
  for (const auto &row : graph.direct_full) {
    for (const auto &parent : closure[row[0]]) {
      auto member = row;
      member[0] = parent;
      graph.members.insert(std::move(member));
    }
  }
  return graph;
}

void verify_lexical(const fs::path &pack, const fs::path &index_path, const std::string &shard_pin, const Graph &graph) {
  const PinnedDatabase shard(pack / "shard-000.sqlite", shard_pin);
  std::map<std::string, CategoryRows> by_path;
  std::map<std::string, Args> aliases;
  for (const auto &row : graph.members) by_path[row[0]].insert(row);
  for (const auto &row : graph.aliases) aliases[row[1]].push_back(row[0]);
  std::map<std::pair<int64_t, int64_t>, Args> source_members;
  CategoryRows source_set;
  auto stmt = prepare(shard.get(), "SELECT p.pid,d.doc_id,p.role,p.section,p.text,d.title,d.url FROM passages p JOIN docs d USING(doc_id)");
  int rc;
  while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
    const auto path = cell(stmt.get(), 3), url = cell(stmt.get(), 6);
    constexpr std::string_view row_prefix = "unllm:category-binding:", class_prefix = "unllm:category-class:";
    const bool is_class = url.starts_with(class_prefix);
    require_membership(is_class || url.starts_with(row_prefix), "Tantivy source URL namespace");
    auto row = split(url.substr((is_class ? class_prefix : row_prefix).size()), '/');
    if (is_class) row.insert(row.begin(), "library-class");
    require_membership(row.size() == 4 && by_path.contains(path) && cell(stmt.get(), 2) == "category/" + path,
                       "Tantivy source role or binding identity");
    require_membership(is_class == (row[0] == "library-class"), "Tantivy row and class namespaces overlap");
    const auto title = graph.title_by_id.find({row[0], row[1]});
    require_membership(title != graph.title_by_id.end() && title->second == cell(stmt.get(), 5),
                       "Tantivy source binding title");
    const auto text = cell(stmt.get(), 4);
    require_membership(text.find(path) != text.npos &&
                           std::ranges::all_of(aliases[path], [&](const auto &alias) { return text.find(alias) != text.npos; }),
                       "Tantivy source path or alias text");
    row.insert(row.begin(), path);
    require_membership(source_set.insert(row).second &&
        source_members.emplace(std::pair{sqlite3_column_int64(stmt.get(), 0), sqlite3_column_int64(stmt.get(), 1)}, row).second,
        "Duplicate Tantivy source membership");
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(shard.get()));
  require_membership(source_set == graph.members, "Tantivy source membership set");

  std::unique_ptr<void, decltype(&us_close)> index(us_open(index_path.c_str()), us_close);
  check(index && us_schema(index.get()) >= 2, "Cannot open live category index");
  check(graph.members.size() < 4096, "Category readback exceeds the declared lookup budget");
  const auto limit = static_cast<uint32_t>(graph.members.size() + 1);
  std::vector<uint32_t> shards(limit);
  std::vector<int64_t> pids(limit), docs(limit);
  std::vector<float> scores(limit);
  auto live = [&](const std::string &role, const std::string &terms, const CategoryRows &expected) {
    const auto n = us_search2(index.get(), terms.c_str(), role.empty() ? nullptr : role.c_str(), nullptr, nullptr, 0, limit,
                              shards.data(), pids.data(), docs.data(), scores.data());
    check(n >= 0 && static_cast<uint32_t>(n) < limit, "Live Tantivy query exceeded bound: " + role);
    CategoryRows actual;
    for (int i = 0; i < n; ++i) {
      const auto match = source_members.find({pids[i], docs[i]});
      require_membership(shards[i] == 0 && match != source_members.end() && actual.insert(match->second).second,
                         "Live Tantivy returned an invalid or duplicate identity: " + role);
    }
    require_membership(actual == expected, "Live Tantivy members differ: " + role + " / " + terms);
  };
  live({}, "categorymembership", graph.members);
  for (const auto &[path, rows] : by_path) {
    live("category/" + path, "categorymembership", rows);
    live("category/" + path, path, rows);
    for (const auto &alias : aliases[path]) live("category/" + path, alias, rows);
  }
  live("category/unregistered", "categorymembership", {});
}

void add_classes(const Json &contracts, std::vector<Member> &classes, CategoryRows &facets) {
  check(contracts.is_array(), "Invalid class contract set");
  for (const auto &contract : contracts.items()) {
    check(contract["qualification"]["level"].text() == "ordinary-header-tested" &&
          contract["interface"]["kind"].text() == "library-class", "Unqualified class category contract");
    const auto id = required_text(contract, "provider_id");
    classes.push_back({{"library-class", id}, id + " " + required_text(contract["interface"], "type"),
                       required_text(contract["source"], "implementation_sha256"),
                       record_hash(contract), required_text(contract, "primary_family")});
    for (const auto *dimension : {"technical_hierarchy", "application"}) {
      const auto values = contract["facets"][dimension];
      check(values.is_array(), "Expected class category facet: " + id);
      for (const auto &value : values.items())
        check(value.is_string() && !value.text().empty() && facets.insert({"library-class", id, dimension, value.text()}).second,
              "Invalid class category facet: " + id);
    }
  }
}

Json rows_json(const CategoryRows &rows) {
  auto result = Json::array();
  for (const auto &row : rows) {
    auto item = Json::array();
    for (const auto &value : row) item.push(Json::string(value));
    result.push(item);
  }
  return result;
}

Json verify_classes(const Json &contracts, const fs::path &root, const Json &files, sqlite3 *db,
                    const Graph &graph, const fs::path &facts, const fs::path &deduced) {
  std::map<std::string, Args> identities;
  CategoryRows keys, direct, members, aliases;
  for (const auto &contract : contracts.items()) {
    const auto interface = contract["interface"], source = contract["source"];
    const auto header = required_text(interface, "header");
    check(fs::path(header).filename() == header && required_text(source, "header") == "headers/" + header,
          "Class contract header differs from its source identity");
    const auto member = "bundle/headers/" + header, expected = required_text(source, "implementation_sha256");
    require_membership(required_text(files, member) == expected && fs::canonical(root / member) == root / member &&
                       sha256(read_file(root / member, 2 * 1024 * 1024)) == expected, "Class implementation pin");
    const auto id = required_text(contract, "provider_id");
    Args key{id, required_text(interface, "type"), header, expected, record_hash(contract)};
    check(identities.emplace(id, key).second, "Repeated class provider");
    keys.insert(key);
  }
  for (const auto &row : graph.direct)
    if (row[1] == "library-class") direct.insert({row[0], row[2]});
  for (const auto &row : graph.members) {
    if (row[1] != "library-class") continue;
    auto key = identities.at(row[2]);
    key.insert(key.begin(), row[0]);
    members.insert(key);
    for (const auto &alias : graph.aliases) {
      if (alias[1] != row[0]) continue;
      auto match = key;
      match.insert(match.begin(), alias[0]);
      aliases.insert(std::move(match));
    }
  }
  compare_query(db, "SELECT provider,cpp_type,header,implementation_sha256,contract_sha256 FROM category_class_identity",
                keys, "SQLite class identity");
  compare_query(db, "SELECT category,provider FROM category_class_direct", direct, "SQLite direct class membership");
  compare_query(db, "SELECT category,provider,cpp_type,header,implementation_sha256,contract_sha256 FROM category_class_membership",
                members, "SQLite class membership");
  compare_query(db, "SELECT alias,c.category,c.provider,c.cpp_type,c.header,c.implementation_sha256,c.contract_sha256 "
                    "FROM category_alias a JOIN category_class_membership c USING(category)",
                aliases, "SQLite class alias membership");
  require_membership(read_relation(facts / "ClassKey.facts") == keys &&
                     read_relation(facts / "DirectClassCategory.facts") == direct, "Soufflé typed class facts");
  for (const auto &[relation, expected] :
       {std::pair{"ClassCategoryMembership.csv", &members}, std::pair{"ClassCategoryAlias.csv", &aliases}})
    require_membership(read_relation(deduced / relation) == *expected &&
                       read_relation(facts / relation) == *expected, std::string("Soufflé ") + relation);
  auto result = Json::object();
  result.set("typed_identities", rows_json(keys));
  result.set("direct_memberships", rows_json(direct));
  result.set("exact_memberships", rows_json(members));
  result.set("exact_alias_memberships", rows_json(aliases));
  return result;
}
} // namespace

Json class_category_expectations(const Json &contracts, const Json &vocabulary) {
  std::vector<Member> classes;
  CategoryRows facets;
  add_classes(contracts, classes, facets);
  const auto graph = derive(classes, facets, vocabulary);
  auto expectations = Json::array();
  for (const auto &row : graph.members) {
    auto result = Json::object(), aliases = Json::array();
    for (const auto &alias : graph.aliases)
      if (alias[1] == row[0]) aliases.push(Json::string(alias[0]));
    result.set("category", Json::string(row[0]));
    result.set("provider_id", Json::string(row[2]));
    result.set("contract_sha256", Json::string(row[4]));
    result.set("direct", Json::boolean(graph.direct.contains({row[0], row[1], row[2]})));
    result.set("aliases", aliases);
    expectations.push(result);
  }
  return expectations;
}

Json category_discovery_readback(const fs::path &root, const Json &manifest, sqlite3 *db,
                                  const CategoryRows &bindings, const CategoryRows &facets,
                                  const Json &class_contracts, const fs::path &work) {
  auto result = Json::object();
  result.set("matches", Json::boolean(false));
  try {
    const auto spec = manifest["interfaces"]["category_discovery"], files = manifest["files"];
    const bool typed_classes = spec["version"].text() == "unllm.qualified-category-discovery/2";
    std::map<std::string, std::string> schema{{"version", typed_classes ? "unllm.qualified-category-discovery/2" :
                                                                        "unllm.qualified-category-discovery/1"},
        {"lexical_pack", "packs/qualified-categories"}, {"facts", "category-facts"}, {"rules", "category-rules.dl"},
        {"nodes", "category_node"}, {"parents", "category_parent"}, {"aliases", "category_alias"},
        {"direct", "category_direct"}, {"membership", "category_membership"}, {"lexical_role_prefix", "category/"},
        {"lexical_query", "categorymembership"}};
    if (typed_classes)
      schema.insert({{"class_alias_logic_relation", "ClassCategoryAlias"}, {"class_direct", "category_class_direct"},
          {"class_identity", "category_class_identity"}, {"class_lexical_target_prefix", "unllm:category-class:"},
          {"class_logic_relation", "ClassCategoryMembership"}, {"class_membership", "category_class_membership"}});
    check(spec.size() == schema.size() && std::ranges::all_of(schema, [&](const auto &kv) {
      return spec[kv.first].text() == kv.second;
    }), "Unsupported category discovery interface");

    const auto projection = pinned_json(root / "cross-check.json", required_text(files, "cross-check.json"));
    check(projection["query_library"].text() == UNLLM_V5_CATEGORY_SEARCH_SHA256, "Tantivy reader pin differs");
    // The reference reader takes a directory lock. Give it a private copy of
    // the pinned index payloads and keep the stage read-only.
    const auto index = work / "tantivy";
    check(fs::create_directory(index), "Expected a fresh Tantivy readback directory");
    for (const auto &[name, pin] : files.members()) {
      if (!name.starts_with("category-facts/") && !name.starts_with("packs/qualified-categories/") &&
          name != "category-rules.dl") continue;
      const auto path = root / name;
      check(fs::canonical(path) == path && sha256(read_file(path, 64 * 1024 * 1024)) == pin.text(),
            "Pinned discovery asset changed: " + name);
      if (name.starts_with("packs/qualified-categories/tantivy/")) {
        const auto copy = index / path.filename();
        check(fs::copy_file(path, copy) && sha256(read_file(copy, 64 * 1024 * 1024)) == pin.text(),
              "Could not preserve pinned Tantivy payload: " + name);
      }
    }
    const auto vocabulary = pinned_json(root / "vocabulary.json", required_text(files, "vocabulary.json"));
    std::vector<Member> providers;
    for (const auto &binding : bindings)
      providers.push_back({{binding[0], binding[1]}, binding[3], binding[6], binding[7], binding[9]});
    auto all_facets = facets;
    if (typed_classes) add_classes(class_contracts, providers, all_facets);
    const auto graph = derive(providers, all_facets, vocabulary["primary_families"]);
    CategoryRows row_direct, row_members;
    for (const auto &row : graph.direct)
      if (row[1] != "library-class") row_direct.insert(row);
    for (const auto &row : graph.members)
      if (row[1] != "library-class") row_members.insert(row);
    compare_query(db, "SELECT id,label FROM category_node", graph.nodes, "SQLite nodes");
    compare_query(db, "SELECT alias,category FROM category_alias", graph.aliases, "SQLite aliases");
    compare_query(db, "SELECT child,parent FROM category_parent", graph.edges, "SQLite parent paths");
    compare_query(db, "SELECT child,ancestor FROM category_ancestor", graph.ancestors, "SQLite inherited paths");
    compare_query(db, "SELECT category,view,logical_id FROM category_direct", row_direct, "SQLite direct membership");
    compare_query(db, "SELECT category,view,logical_id,binding_sha256,contract_sha256 FROM category_membership",
                  row_members, "SQLite inherited membership");
    const auto deduced = work / "deduced";
    check(fs::create_directory(deduced), "Expected a fresh category relation directory");
    const fs::path facts = root / "category-facts";
    run({fs::path(UNLLM_SOURCE_DIR) / ".deps/bin/souffle", "-F", facts, "-D", deduced, root / "category-rules.dl"});
    require_membership(read_relation(deduced / "CategoryAncestor.csv") == graph.ancestors &&
                          read_relation(facts / "CategoryAncestor.csv") == graph.ancestors, "Soufflé ancestor paths");
    require_membership(read_relation(deduced / "CategoryMembership.csv") == row_members &&
                          read_relation(facts / "CategoryMembership.csv") == row_members, "Soufflé membership");
    if (typed_classes)
      result.set("classes", verify_classes(class_contracts, root, files, db, graph, facts, deduced));
    verify_lexical(root / "packs/qualified-categories", index,
                   required_text(files, "packs/qualified-categories/shard-000.sqlite"), graph);
    result.set("paths", Json::number(graph.nodes.size()));
    result.set("aliases", Json::number(graph.aliases.size()));
    result.set("direct_memberships", Json::number(row_direct.size()));
    result.set("inherited_memberships", Json::number(row_members.size() - row_direct.size()));
    result.set("exact_memberships", rows_json(row_members));
    result.set("matches", Json::boolean(true));
  } catch (const MembershipMismatch &error) {
    result.set("mismatch", Json::string(error.what()));
  }
  return result;
}
}
