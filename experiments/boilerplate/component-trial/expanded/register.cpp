// Register typed providers from the packaged operation table in a private
// bundle.
#include "unllm/symbolic/common.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
const fs::path expanded = BRICK_FORMAT_DIR;
Json read(const fs::path &p) { return Json::parse(read_file(p)); }
void write(const fs::path &p, const Json &j) {
  std::ofstream f(p);
  f.exceptions(std::ios::badbit | std::ios::failbit);
  f << j.dump() << '\n';
  f.close();
}
Json fields(std::initializer_list<std::pair<std::string, std::string>> pairs) {
  auto o = Json::object();
  for (auto &[k, v] : pairs)
    o.set(k, Json::string(v));
  return o;
}
Json strings(std::initializer_list<std::string> values) {
  auto a = Json::array();
  for (auto &v : values)
    a.push(Json::string(v));
  return a;
}
std::vector<std::string> split(const std::string &s, char separator) {
  std::istringstream in(s);
  std::vector<std::string> result;
  for (std::string v; std::getline(in, v, separator);)
    result.push_back(v);
  return result;
}
struct Group {
  int last;
  std::string family;
  Json packages;
  std::string upstream;
};
const std::vector<Group> groups{
    {8, "structure", strings({"Qt6Core", "pugixml"}),
     "Qt QJsonDocument/QSaveFile and pugixml XPath"},
    {20, "text_ops", strings({"Qt6Core"}),
     "libstdc++ algorithms, string and iostream; Qt QSaveFile"},
    {30, "path_ops", strings({}), "libstdc++ std::filesystem"},
    {40, "sql_ops", strings({"sqlite3", "Qt6Core"}),
     "SQLite prepared statements, backup API and Qt QTemporaryFile"},
    {50, "archive_ops", strings({"libarchive", "Qt6Core"}),
     "libarchive read/write APIs and Qt QSaveFile"}};
void prepare_fixture(const fs::path &bundle) {
  if (!fs::create_directory(bundle))
    throw std::runtime_error("Fixture directory exists");
  fs::create_directory(bundle / "headers");
  auto trial = expanded.parent_path();
  fs::copy(trial / "providers", bundle / "providers",
           fs::copy_options::recursive);
  auto cards = read(trial / "components.json");
  auto catalog = Json::array();
  for (auto &c : cards.items()) {
    fs::copy_file(trial / c["source"].text(),
                  bundle / "headers" / c["header"].text());
    auto record = fields(
        {{"id", c["id"].text()}, {"description", c["description"].text()}});
    record.set("outputs", c["outputs"]);
    catalog.push(record);
  }
  write(bundle / "components.json", cards);
  write(bundle / "catalog.json", catalog);
  write(bundle / "reviews.json", Json::object());
}
void populate(const fs::path &bundle, int count, bool fixture) {
  auto cards = read(bundle / "catalog.json"),
       components = read(bundle / "components.json");
  const auto contracts = bundle / "providers/contracts.json";
  auto schema = read(contracts), outcomes = schema["outcomes"],
       providers = schema["providers"], types = schema["types"];
  if (!fixture) {
    auto base = Json::array();
    for (auto &[name, definition] : outcomes.members())
      base.push(Json::string(name));
    schema.set("base_outcomes", base);
    types.set("named_lists",
              Json::string("std::map<std::string, std::vector<std::string>>"));
    write(bundle / "trained-catalog.json", cards);
  }
  std::istringstream table(read_file(expanded / "operations.tsv"));
  std::map<std::string, Json> registrations;
  std::set<std::string> copied;
  int index = 0;
  for (std::string line; std::getline(table, line);) {
    if (line.empty() || line.front() == '#')
      continue;
    ++index;
    auto t = split(line, '|');
    if (t.size() != 6)
      throw std::runtime_error("Malformed operation row " +
                               std::to_string(index));
    auto &effect = t[0];
    if (index > count ||
        (fixture && effect != "sort_lines" && effect != "reverse_order" &&
         effect != "byte_lengths"))
      continue;
    const auto &group = *std::find_if(groups.begin(), groups.end(),
                                      [&](auto &g) { return index <= g.last; });
    std::ostringstream id;
    id << 'x' << std::setfill('0') << std::setw(2) << index;
    auto header = group.family + ".hpp";
    if (copied.insert(header).second)
      fs::copy_file(expanded / header, bundle / "headers" / header,
                    fs::copy_options::overwrite_existing);
    auto record = fields({{"id", id.str()}, {"description", t[5]}});
    record.set("outputs", strings({t[5]}));
    if (!fixture)
      record.set("tags", Json::array());
    cards.push(record);
    auto component = record.clone();
    component.set("operation", Json::string(effect));
    component.set("header", Json::string(header));
    component.set("source", Json::string("expanded/" + header));
    component.set("packages", group.packages);
    if (!fixture)
      component.set("provenance", fields({{"implementation", group.upstream},
                                          {"binding", t[3]}}));
    components.push(component);
    auto params = Json::object(), args = Json::array();
    for (auto &p : split(t[4], ',')) {
      auto v = split(p, ':');
      if (v.size() != 2 || params.contains(v[0]))
        throw std::runtime_error("Invalid parameter " + p);
      params.set(v[0], Json::string(v[1]));
      args.push(Json::string(v[0]));
    }
    auto definition = fields({{"meaning", t[5]}});
    definition.set("parameters", params);
    outcomes.set(effect, definition);
    auto provider = fields({{"id", effect},
                            {"brick", id.str()},
                            {"effect", effect},
                            {"from", t[1]},
                            {"to", t[2]},
                            {"call", t[3]},
                            {"header", header}});
    if (!fixture)
      provider.set("args", args);
    providers.push(provider);
    if (!registrations.emplace(effect, provider).second)
      throw std::runtime_error("Duplicate " + effect);
    if (t[1] == "in:application/x-tar") {
      auto zip = provider.clone();
      zip.set("id", Json::string(effect + "_zip"));
      zip.set("from", Json::string("in:application/zip"));
      providers.push(zip);
    }
  }
  if (index != 50)
    throw std::runtime_error("Expected fifty operation definitions");
  auto adapter = [&](std::string base, std::string id, Json changes,
                     bool retain_effect = false) {
    auto entry = registrations.at(base).clone();
    entry.set("id", Json::string(id));
    if (!retain_effect)
      entry.erase("effect");
    for (auto &[k, v] : changes.members())
      entry.set(k, v);
    providers.push(entry);
  };
  if (!fixture) {
    for (std::string base : {"named_lists", "named_sets", "nested_lists"}) {
      adapter(base, "read_" + base, Json::object());
      auto port = registrations.at(base)["to"].text();
      adapter(base, "write_" + base,
              fields({{"brick", "j85"},
                      {"call", port == "layers" ? "bricks::save_groups"
                                                : "bricks::save_named"},
                      {"from", port},
                      {"to", "out:application/json"}}));
    }
    for (auto &card : components.items()) {
      auto id = card["id"].text();
      if (id == "j85" || id == "g83")
        card["packages"].push(Json::string("Qt6Core"));
      if (id == "j85")
        card["packages"].push(Json::string("pugixml"));
    }
    fs::copy_file(expanded / "structure.hpp",
                  bundle / "providers/structure.hpp",
                  fs::copy_options::overwrite_existing);
    adapter("reverse_order", "reverse_groups",
            fields({{"from", "layers"}, {"to", "layers"}}), true);
  }
  adapter("sort_lines", "read_lines",
          fields({{"call", "bricks::lines"},
                  {"from", "in:text/plain"},
                  {"to", "strings"}}));
  adapter("sort_lines", "write_lines",
          fields({{"call", "bricks::save_lines"},
                  {"from", "strings"},
                  {"to", "out:text/plain"}}));
  if (!fixture) {
    types.set("decoded_bytes", Json::string("brick_data::ByteFile"));
    fs::copy_file(expanded / "expand_temp.hpp",
                  bundle / "providers/expand_temp.hpp",
                  fs::copy_options::overwrite_existing);
    providers.push(fields({{"id", "gzip_intermediate"},
                           {"brick", "g83"},
                           {"from", "in:application/gzip"},
                           {"to", "decoded_bytes"},
                           {"effect", "original_bytes"},
                           {"header", "expand_temp.hpp"},
                           {"call", "bricks::expand_bytes"}}));
    providers.push(fields({{"id", "decoded_text"},
                           {"brick", "x09"},
                           {"from", "decoded_bytes"},
                           {"to", "strings"},
                           {"header", "text_ops.hpp"},
                           {"call", "bricks::decoded_lines"}}));
  }
  write(bundle / "catalog.json", cards);
  write(bundle / "components.json", components);
  write(contracts, schema);
  auto reviews = read(bundle / "reviews.json");
  reviews.set("catalog", cards);
  write(bundle / "reviews.json", reviews);
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 3)
    throw std::runtime_error(
        "Usage: brick-register BUNDLE {25|50|learning-fixture}");
  fs::path bundle = argv[1];
  std::string mode = argv[2];
  if (mode == "learning-fixture")
    prepare_fixture(bundle);
  else if (mode != "25" && mode != "50")
    throw std::runtime_error("Unsupported bundle size");
  populate(bundle, mode == "25" ? 25 : 50, mode == "learning-fixture");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
