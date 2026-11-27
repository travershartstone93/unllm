#include "unllm/symbolic/process.h"

#include <filesystem>
#include <iostream>
#include <set>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace unllm::native;

struct Roots {
  fs::path repo, corpus;
};

bool is_sha256(std::string_view pin) {
  return pin.size() == 64 && pin.find_first_not_of("0123456789abcdef") == pin.npos;
}

fs::path verified_input(const Roots &roots, const Json &pins, const std::string &reference) {
  const auto delimiter = reference.find(':');
  const auto scope = reference.substr(0, delimiter);
  if (delimiter == reference.npos || (scope != "repo" && scope != "corpus"))
    throw Unsupported("Expected a repo: or corpus: input reference");
  const fs::path relative = reference.substr(delimiter + 1);
  if (relative.empty() || relative.is_absolute())
    throw Unsupported("Expected a relative input path: " + reference);
  for (const auto &part : relative)
    if (part == "." || part == "..")
      throw Unsupported("Unexpected path component: " + reference);

  const auto pin = required_text(pins, reference);
  if (!is_sha256(pin)) throw Unsupported("Invalid input SHA-256: " + reference);
  const auto &root = scope == "repo" ? roots.repo : roots.corpus;
  const auto path = fs::canonical(root / relative);
  const auto inside = path.lexically_relative(root);
  if (inside.empty() || *inside.begin() == "..")
    throw Unsupported("Input leaves its declared root: " + reference);
  // The discovery command checks the package members against this manifest.
  const auto pinned = fs::is_directory(path) ? path / "manifest.json" : path;
  if (!fs::is_regular_file(pinned) || sha256(read_file(pinned, 64 * 1024 * 1024)) != pin)
    throw Unsupported("Input SHA-256 mismatch: " + reference);
  return path;
}

std::vector<std::string> command(const fs::path &cli, const Roots &roots,
                                 const Json &pins, const Json &arguments) {
  if (!arguments.is_array() || arguments.size() == 0 || arguments.size() > 8)
    throw Unsupported("Expected 1 to 8 CLI arguments");

  std::vector<std::string> argv{cli.string()};
  for (const auto &item : arguments.items()) {
    const auto arg = item.text();
    if (arg.starts_with("repo:") || arg.starts_with("corpus:")) {
      if (arg.find('\0') != arg.npos) throw Unsupported("Invalid input reference");
      argv.push_back(verified_input(roots, pins, arg).string());
    } else {
      // Flags, digests and question IDs are literal arguments. Paths require a root.
      constexpr std::string_view token_chars =
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
      if (arg.empty() || arg.find_first_not_of(token_chars) != arg.npos)
        throw Unsupported("Expected a literal argument or a rooted input reference");
      argv.push_back(arg);
    }
  }
  return argv;
}

Json check_case(const Json &entry, const fs::path &cli, const Roots &roots,
                const Json &pins) {
  fields_only(entry, {"name", "args", "exit_code", "stdout_sha256", "oracle"});
  const auto want_exit = entry["exit_code"];
  if (!want_exit.is_integer() || want_exit.integer() < 0 || want_exit.integer() > 255)
    throw Unsupported("Invalid expected exit code");
  const auto want_sha = required_text(entry, "stdout_sha256");
  if (!is_sha256(want_sha)) throw Unsupported("Invalid expected stdout SHA-256");

  const auto oracle = required_text(entry, "oracle");
  const auto argv = command(cli, roots, pins, entry["args"]);
  auto child = Process(argv, roots.repo.string(), 1024 * 1024).finish(after_ms(5000));
  const auto got_sha = sha256(child.out);
  const bool matched = child.exit_code == want_exit.integer() && got_sha == want_sha;

  auto verdict = Json::object();
  verdict.set("name", entry["name"]);
  verdict.set("oracle", Json::string(oracle));
  verdict.set("expected_exit_code", want_exit);
  verdict.set("exit_code", Json::number(child.exit_code));
  verdict.set("expected_stdout_sha256", Json::string(want_sha));
  verdict.set("stdout_sha256", Json::string(got_sha));
  verdict.set("passed", Json::boolean(matched));
  if (!matched) {
    std::cerr << "FAIL " << entry["name"].text() << "\n"
              << "  Expected exit " << want_exit.integer() << " and stdout SHA-256 " << want_sha << "\n"
              << "  Observed exit " << child.exit_code << " and stdout SHA-256 " << got_sha << "\n";
  }
  return verdict;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 5)
    throw Unsupported("Usage: v5-h5b-replay-checks MANIFEST GOAL_DRAFT_BINARY REPO_ROOT CORPUS_ROOT");
  const auto bytes = read_file(argv[1], 1024 * 1024);
  const auto manifest = Json::parse(bytes);
  fields_only(manifest, {"schema", "provenance", "inputs", "cases"});
  if (manifest["schema"].text() != "unllm.h5b-cli-replay/1")
    throw Unsupported("Unsupported H5b replay manifest schema");
  const auto entries = manifest["cases"], pins = manifest["inputs"];
  if (!entries.is_array() || entries.size() == 0 || entries.size() > 256 || !pins.is_object())
    throw Unsupported("Expected 1 to 256 replay cases and an input pin object");

  std::set<std::string> names;
  for (const auto &entry : entries.items()) {
    const auto name = required_text(entry, "name");
    if (!names.insert(name).second) throw Unsupported("Duplicate replay case: " + name);
  }

  const auto cli = fs::canonical(argv[2]);
  const auto cli_sha = sha256(read_file(cli, 64 * 1024 * 1024));
  const Roots roots{fs::canonical(argv[3]), fs::canonical(argv[4])};
  if (!fs::is_directory(roots.repo) || !fs::is_directory(roots.corpus))
    throw Unsupported("Expected a checkout directory and a corpus directory");

  auto verdicts = Json::array();
  int passed = 0;
  for (const auto &entry : entries.items()) {
    try {
      const auto verdict = check_case(entry, cli, roots, pins);
      if (verdict["passed"].flag()) ++passed;
      verdicts.push(verdict);
    } catch (const std::exception &error) {
      throw Unsupported(entry["name"].text() + ": " + error.what());
    }
  }

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.h5b-cli-replay-receipt/1"));
  receipt.set("manifest_sha256", Json::string(sha256(bytes)));
  receipt.set("binary_sha256", Json::string(cli_sha));
  receipt.set("cases", verdicts);
  receipt.set("passed", Json::number(passed));
  receipt.set("failed", Json::number(entries.size() - passed));
  std::cout << canonical(receipt) << '\n';
  return std::size_t(passed) == entries.size() ? 0 : 1;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
