#include "oracle.h"
// Run the frozen H001–H100 interface against the independently recorded
// answers.
#include "unllm/symbolic/process.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unicode/utf8.h>

using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
const fs::path suite = END_USER_SUITE;
const char *labels[] = {"ordinary", "boundary", "empty", "transfer", "sparse"};

void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}

Json tasks(const Json &gold) {
  std::istringstream input(read_file(suite / "tasks.txt"));
  int domain = -1;
  std::string family;
  auto list = Json::array();
  for (std::string line; std::getline(input, line);) {
    if (line.starts_with("# ")) {
      ++domain;
      family = line.substr(2);
      continue;
    }
    auto sep = line.find(" @@ ");
    require(sep != std::string::npos, "Missing task query");
    auto ref = gold.at(list.size());
    require(ref["family"].text() == family &&
                ref["prompt"].text().starts_with(line.substr(0, sep) + "\n"),
            "Frozen task changed");
    auto queries = Json::array(), formats = Json::array(),
         task = Json::object();
    while (sep != std::string::npos) {
      auto start = sep + 4;
      sep = line.find(" @@ ", start);
      auto query =
          line.substr(start, sep == std::string::npos ? sep : sep - start);
      bool json = query.starts_with("JSON ");
      queries.push(Json::string(json ? query.substr(5) : query));
      formats.push(Json::string(json ? "JSON" : "text"));
    }
    for (auto key : {"id", "family", "prompt"})
      task.set(key, ref[key]);
    task.set("domain", Json::number(domain));
    task.set("queries", queries);
    task.set("formats", formats);
    list.push(task);
  }
  require(list.size() == 100 && list.size() == gold.size() && domain == 9,
          "Incomplete frozen task manifest");
  return list;
}

std::string unhex(const std::string &input) {
  auto nibble = [](char c) {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    throw std::runtime_error("Bad fixture encoding");
  };
  require(input.size() % 2 == 0, "Odd fixture byte count");
  std::string data;
  for (std::size_t i = 0; i < input.size(); i += 2)
    data.push_back(
        static_cast<char>(16 * nibble(input[i]) + nibble(input[i + 1])));
  return data;
}

void materialize(const fs::path &root, const Json &entries) {
  require(entries.is_object(), "Missing frozen fixture");
  for (auto &[name, payload] : entries.members()) {
    fs::path relative(name);
    require(!relative.empty() && !relative.is_absolute() &&
                relative.lexically_normal() == relative &&
                *relative.begin() != ".." && relative != ".",
            "Invalid fixture path");
    auto path = root / relative;
    if (payload.type() == json_type_null) {
      fs::create_directories(path);
      continue;
    }
    fs::create_directories(path.parent_path());
    require(payload.is_string() || payload["hex"].is_string(),
            "Unexpected fixture payload");
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file << (payload.is_string() ? payload.text()
                                 : unhex(payload["hex"].text()));
    file.close();
  }
}

Json text_lines(const std::string &raw) {
  Json lines = Json::array();
  int32_t i = 0, start = 0, n = static_cast<int32_t>(raw.size());
  while (i < n) {
    auto begin = i;
    UChar32 c;
    U8_NEXT(raw, i, n, c);
    require(c >= 0, "Invalid UTF-8 output");
    if (c == '\n' || c == '\r' || c == '\v' || c == '\f' ||
        (c >= 0x1c && c <= 0x1e) || c == 0x85 || c == 0x2028 || c == 0x2029) {
      lines.push(Json::string(raw.substr(start, begin - start)));
      if (c == '\r' && i < n && raw[i] == '\n')
        ++i;
      start = i;
    }
  }
  if (start < n)
    lines.push(Json::string(raw.substr(start)));
  return lines;
}

Json read_output(const fs::path &path, bool json) {
  if (!fs::is_regular_file(fs::symlink_status(path)) ||
      fs::file_size(path) > 262144)
    return {};
  auto bytes = read_file(path, 262144);
  auto lines =
      text_lines(bytes); // Also check UTF-8 before parsing structured output.
  return json ? Json::parse(bytes) : lines;
}

Json assess(const Json &task, const Json &domain, const Json &expected,
            const std::string &label, const fs::path &program,
            const fs::path &root) {
  fs::create_directories(root);
  auto input = root / "input", output = root / "output";
  require(fs::create_directory(input) && fs::create_directory(output),
          "Fixture directory already exists");
  materialize(input, domain["splits"][label]);
  std::vector<std::string> command = {"prlimit",
                                      "--cpu=6:6",
                                      "--fsize=4194304:4194304",
                                      "--as=805306368:805306368",
                                      "--core=0:0",
                                      "--",
                                      "bwrap",
                                      "--die-with-parent",
                                      "--unshare-all",
                                      "--new-session",
                                      "--ro-bind",
                                      "/usr",
                                      "/usr",
                                      "--symlink",
                                      "usr/lib",
                                      "/lib",
                                      "--symlink",
                                      "usr/lib",
                                      "/lib64",
                                      "--dev",
                                      "/dev",
                                      "--tmpfs",
                                      "/tmp",
                                      "--ro-bind",
                                      program,
                                      "/prog",
                                      "--ro-bind",
                                      input,
                                      "/input",
                                      "--bind",
                                      output,
                                      "/output",
                                      "--chdir",
                                      "/output",
                                      "/prog",
                                      "/input/" + domain["name"].text()};
  auto formats = task["formats"].items();
  std::vector<std::string> destinations;
  for (auto fmt : formats) {
    auto file = "result-" + std::to_string(destinations.size() + 1) +
                (fmt.text() == "JSON" ? ".json" : ".txt");
    destinations.push_back(file);
    command.push_back(file);
  }
  auto check = Json::object();
  check.set("pass_", Json::boolean(false));
  try {
    auto result = Process(command).finish(after_ms(10000));
    auto observed = Json::array();
    for (std::size_t i = 0; i < formats.size(); ++i)
      observed.push(
          read_output(output / destinations[i], formats[i].text() == "JSON"));
    bool passed =
        result.exit_code == 0 && canonical(observed) == canonical(expected);
    check.set("pass_", Json::boolean(passed));
    check.set("exit", Json::number(result.exit_code));
    if (!passed) {
      check.set("expected", expected);
      check.set("observed", observed);
    }
  } catch (const ResourceLimit &e) {
    check.set("error", Json::string(e.what()));
  } catch (const std::exception &e) {
    check.set("error", Json::string(e.what()));
  }
  return check;
}
} // namespace

int main(int argc, char **argv) try {
  auto gold = Json::parse(read_file(suite / "gold.json"));
  auto list = tasks(gold);
  if (argc == 2 && std::string_view(argv[1]) == "--verify-gold") {
    hard_suite::verify_gold(list, gold,
                            Json::parse(read_file(suite / "oracle-rows.json")));
    return 0;
  }
  if (argc == 2 && std::string_view(argv[1]) == "--tasks") {
    std::cout << list.dump() << '\n';
    return 0;
  }
  bool held = argc == 4 && std::string_view(argv[3]) == "held";
  require(argc == 3 || held,
          "Usage: brick-end-user-check PROGRAM OUTPUT_DIR [held] | --tasks");
  auto id = std::getenv("HARD_CASE");
  require(id, "Set HARD_CASE");
  auto domains = Json::parse(read_file(suite / "fixture-inputs.json"));
  auto program = fs::canonical(argv[1]), root = fs::absolute(argv[2]);
  for (std::size_t i = 0; i < list.size(); ++i) {
    auto t = list.at(i);
    if (t["id"].text() != id)
      continue;
    auto domain = domains.at(t["domain"].integer()), checks = Json::object();
    for (int j = held ? 3 : 0; j < (held ? 5 : 3); ++j) {
      auto label = labels[j];
      checks.set(label, assess(t, domain, gold.at(i)["expected"][label], label,
                               program, root / label));
    }
    auto report = Json::object();
    report.set("checks", checks);
    std::cout << report.dump() << '\n';
    return 0;
  }
  throw std::runtime_error("Unknown HARD_CASE");
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
