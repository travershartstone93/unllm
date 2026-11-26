// Index reachable effects before the first transformation and unambiguous MIME
// aliases.
#include "unllm/symbolic/common.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <unistd.h>
using namespace unllm::native;
namespace fs = std::filesystem;
using Names = std::set<std::string>;

namespace {
void load_types(const fs::path &path, std::map<std::string, Names> &by_type) {
  std::ifstream input(path);
  if (!input)
    throw std::runtime_error("Cannot read " + path.string());
  for (std::string line; std::getline(input, line);) {
    std::istringstream fields(line.substr(0, line.find('#')));
    std::string mime, ext;
    if (!(fields >> mime))
      continue;
    while (fields >> ext)
      by_type[mime].insert(ext);
  }
}

Json index_formats(Json schema) {
  auto providers = schema["providers"].items();
  std::map<std::string, Names> adapters, effects, by_type, meanings;
  Names sources;
  for (const auto &p : providers) {
    auto from = required_text(p, "from"), to = required_text(p, "to");
    if (from.starts_with("in:"))
      sources.insert(from);
    auto effect = p["effect"].text();
    if (!effect.empty())
      effects[from].insert(effect);
    else if (!to.starts_with("out:"))
      adapters[from].insert(to);
  }
  load_types(fs::path(MIME_DEFAULTS), by_type);
  // Match the ordered system MIME files consulted by the historical catalog
  // tool.
  for (auto file :
       {"/etc/mime.types", "/etc/httpd/mime.types",
        "/etc/httpd/conf/mime.types", "/etc/apache/mime.types",
        "/etc/apache2/mime.types", "/usr/local/etc/httpd/conf/mime.types",
        "/usr/local/lib/netscape/mime.types",
        "/usr/local/etc/mime.types"}) {
    if (fs::is_regular_file(file))
      load_types(file, by_type);
  }
  Json entry = Json::object(), terms = Json::object();
  for (const auto &source : sources) {
    Names seen{source}, outcomes;
    std::vector<std::string> queue{source};
    for (std::size_t i = 0; i < queue.size(); ++i) {
      const auto port = queue[i];
      outcomes.insert(effects[port].begin(), effects[port].end());
      for (const auto &next : adapters[port])
        if (seen.insert(next).second)
          queue.push_back(next);
    }
    auto mime = source.substr(3);
    Json out = Json::array();
    for (const auto &effect : outcomes)
      out.push(Json::string(effect));
    entry.set(mime, out);
    if (mime == "application/octet-stream")
      continue;
    auto subtype = mime.substr(mime.rfind('/') + 1);
    if (subtype.starts_with("x-"))
      subtype.erase(0, 2);
    by_type[mime].insert(subtype);
    for (auto name : by_type[mime]) {
      if (name.size() < 2 ||
          !std::all_of(name.begin(), name.end(),
                       [](unsigned char c) { return std::isalnum(c); }))
        continue;
      std::transform(name.begin(), name.end(), name.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      meanings[name].insert(mime);
    }
  }
  for (const auto &[name, types] : meanings)
    if (types.size() == 1)
      terms.set(name, Json::string(*types.begin()));
  schema.set("entry_outcomes", entry);
  schema.set("format_terms", terms);
  return schema;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 2)
    throw std::runtime_error("Usage: brick-index-formats CONTRACTS.json");
  fs::path input = fs::canonical(argv[1]);
  auto schema = index_formats(Json::parse(read_file(input)));
  auto name = input.string() + ".new.XXXXXX";
  int fd = mkstemp(name.data());
  if (fd == -1)
    throw std::runtime_error("Cannot stage new index");
  close(fd);
  try {
    std::ofstream file(name);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file << schema.dump() << '\n';
    file.close();
    fs::permissions(name, fs::status(input).permissions());
    fs::rename(name, input);
  } catch (...) {
    fs::remove(name);
    throw;
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
