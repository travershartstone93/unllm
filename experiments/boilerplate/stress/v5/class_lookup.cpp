// Join the compact class interface to the header emitter by class and operation
// identity.
#include "pinned_database.h"
#include "unllm/symbolic/common.h"
#include "unllm/symbolic/process.h"
#include <iostream>
#include <map>
#include <set>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
Json pinned_json(const fs::path &file, const std::string &pin) {
  auto bytes = read_file(file, 64 * 1024 * 1024);
  if (sha256(bytes) != pin)
    throw std::runtime_error("Digest mismatch for " + file.filename().string());
  return Json::parse(bytes);
}
Json lookup(const fs::path &package, const std::string &pin,
            const Json &artifact, const Json &properties) {
  auto manifest = pinned_json(package / "manifest.json", pin);
  if (manifest["schema"].text() != "unllm.staged-acquisition/1")
    throw Unsupported("Unsupported package schema");
  auto ids = Json::array(), methods = artifact["methods"],
       operations = Json::array();
  if (artifact["kind"].text() != "header")
    throw Unsupported("Expected header artifact");
  const auto value_type = required_text(artifact, "value_type");
  if (methods.is_array()) {
    for (const auto &m : methods.items())
      operations.push(Json::string(required_text(m, "operation")));
  } else if (methods.is_object()) {
    for (const auto &[_, op] : methods.members()) {
      if (!op.is_string() || op.text().empty())
        throw Unsupported("Invalid requested operation");
      operations.push(op);
    }
  }
  if (!operations.size())
    throw Unsupported("Missing required methods");
  const auto view = manifest["interfaces"]["library_class"];
  if (!manifest["interfaces"].contains("library_class"))
    return ids;
  if (view["version"].text() != "unllm.library-class/1" ||
      view["contracts"].text() != "class-contracts.json")
    throw Unsupported("Unsupported class contract view");
  const auto files = manifest["files"];
  const auto contracts =
      pinned_json(package / "class-contracts.json",
                  required_text(files, "class-contracts.json"));
  const auto library =
      pinned_json(package / "bundle/providers/library.json",
                  required_text(files, "bundle/providers/library.json"));
  if (!contracts.is_array())
    throw Unsupported("Expected class contract array");
  std::map<std::string, Json> by_provider;
  for (const auto &c : contracts.items())
    if (!by_provider.emplace(required_text(c, "provider_id"), c).second)
      throw Unsupported("Duplicate class contract");
  v5::PinnedDatabase db(package / "contracts.sqlite",
                        required_text(files, "contracts.sqlite"));
  // Every required operation and property must belong to this very provider.
  auto q = v5::prepare(db.get(), R"SQL(
    SELECT json_object('id',b.provider,'type',b.type,'header',b.header,'cpp',v.cpp_type,
                       'op',m.operation,'member',m.member,'parameter',m.parameter,'result',m.result,
                       'contract_hash',b.contract_hash)
    FROM class_binding b JOIN class_value_type v USING(provider) JOIN class_method m USING(provider)
    WHERE b.level='ordinary-header-tested' AND v.name=?1
      AND m.operation IN (SELECT value FROM json_each(?2))
      AND NOT EXISTS (SELECT 1 FROM json_each(?2) AS need WHERE NOT EXISTS
            (SELECT 1 FROM class_method x WHERE x.provider=b.provider AND x.operation=need.value))
      AND NOT EXISTS (SELECT 1 FROM json_each(?3) AS need WHERE NOT EXISTS
            (SELECT 1 FROM property x WHERE x.provider=b.provider AND x.name=need.value AND x.status='observed'))
    ORDER BY b.provider,m.operation
  )SQL");
  v5::bind_text(q, 1, value_type);
  v5::bind_text(q, 2, operations.dump());
  v5::bind_text(q, 3, properties.dump());
  std::set<std::string> seen;
  int rc;
  while ((rc = sqlite3_step(q.get())) == SQLITE_ROW) {
    const auto row = Json::parse(
        reinterpret_cast<const char *>(sqlite3_column_text(q.get(), 0)));
    const auto id = required_text(row, "id");
    const auto &contract = by_provider.at(id);
    const auto interface = contract["interface"];
    if (required_text(library["value_types"], value_type) !=
            required_text(row, "cpp") ||
        required_text(interface["value_types"], value_type) !=
            required_text(row, "cpp"))
      throw Unsupported("Value type mismatch");
    Json found;
    for (const auto &c : library["classes"].items()) {
      if (c["brick"].text() != id)
        continue;
      if (!found.null())
        throw Unsupported("Duplicate legacy class identity");
      found = c;
    }
    for (const auto *key : {"type", "header"})
      if (required_text(found, key) != required_text(row, key) ||
          required_text(interface, key) != required_text(row, key))
        throw Unsupported(
            "Class binding differs from the pinned contract or library");
    auto method = found["methods"][required_text(row, "op")];
    auto declared = interface["methods"][required_text(row, "op")];
    for (const auto *key : {"member", "parameter", "result"})
      if (required_text(method, key) != required_text(row, key) ||
          required_text(declared, key) != required_text(row, key))
        throw Unsupported("Class method binding differs");
    if (seen.insert(id).second) {
      if (contract["schema"].text() != "unllm.library-class/1" ||
          interface["kind"].text() != "library-class" ||
          contract["qualification"]["level"].text() != "ordinary-header-tested")
        throw Unsupported("Class qualification differs");
      for (const auto &required : properties.items())
        if (contract["claims"][required.text()]["status"].text() != "observed")
          throw Unsupported("Class property evidence differs");
      // The miner hashes each pretty-printed, sorted record including its final
      // LF.
      Process format({"jq", "-S", "."});
      const auto deadline = after_ms(5000);
      format.write(contract.dump(), deadline);
      const auto formatted = format.finish(deadline);
      if (formatted.exit_code ||
          sha256(formatted.out) != required_text(row, "contract_hash"))
        throw Unsupported("Class contract digest differs");
      ids.push(Json::string(id));
    }
  }
  if (rc != SQLITE_DONE)
    throw std::runtime_error(sqlite3_errmsg(db.get()));
  return ids;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc < 4 || argc > 12)
    throw std::runtime_error("Usage: v5-class-lookup PACKAGE PIN SPEC "
                             "[REQUIRED_OBSERVED_PROPERTY ...]");
  auto properties = Json::array();
  for (int i = 4; i < argc; ++i)
    properties.push(Json::string(argv[i]));
  auto spec = Json::parse(read_file(argv[3]));
  std::cout << lookup(fs::canonical(argv[1]), argv[2], spec["artifact"],
                      properties)
                   .dump()
            << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
