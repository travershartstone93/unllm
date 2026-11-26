// Check first-party source, including pending files, without scanning build
// SDKs.
#include "unllm/symbolic/process.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
const std::regex
    shebang(R"(^#![^\r\n]*\b(python(w|[0-9.]+)?|pypy[0-9.]*)([[:space:]]|$))",
            std::regex::icase);
const std::regex inline_host(
    R"((^|[;&|(]|[[:space:]]exec)[[:space:]]*([[:alnum:]_./-]+/)?(python[0-9.]*|pypy[0-9.]*)([[:space:]]+-[BEIsSu]*[[:space:]])*[[:space:]]+(-c[[:space:]]|-[[:space:]]+<<|<<|-m[[:space:]]))");
const std::regex
    heredoc(R"(<<-?[[:space:]]*['"]?(PYTHON|PY)['"]?([[:space:];]|$))");
std::string violation(const fs::path &p) {
  std::string ext = p.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  if (ext == ".py" || ext == ".pyw" || ext == ".pyi")
    return "Python source";
  if (ext == ".pyc" || ext == ".pyo" || ext == ".pyz" || ext == ".pyzw")
    return "Python bytecode or application archive";
  if (fs::is_symlink(p)) {
    auto target = fs::read_symlink(p);
    static const std::regex interpreter("^(python|pypy)([0-9.]+)?$",
                                        std::regex::icase);
    if (std::regex_match(target.filename().string(), interpreter))
      return "Python interpreter symlink";
    static const std::regex target_source(R"(\.py(c|o|w|i|z|zw)?$)",
                                          std::regex::icase);
    if (std::regex_search(target.filename().string(), target_source))
      return "Python source or bytecode symlink";
    return {};
  }
  if (!fs::is_regular_file(p))
    return {};
  std::ifstream f(p, std::ios::binary);
  if (!f)
    throw std::runtime_error("Cannot inspect " + p.string());
  char prefix[256];
  f.read(prefix, sizeof prefix);
  std::string intro(prefix, f.gcount());
  auto first = intro.substr(0, intro.find('\n'));
  if (std::regex_search(first, shebang))
    return "Python interpreter entry point";
  bool shell = ext == ".sh" ||
               (first.starts_with("#!") && first.find("sh") != first.npos);
  if (!shell)
    return {};
  f.clear();
  f.seekg(0);
  for (std::string line; std::getline(f, line);) {
    auto start = line.find_first_not_of(" \t");
    if (start == line.npos || line[start] == '#')
      continue;
    if (std::regex_search(line, inline_host) ||
        std::regex_search(line, heredoc))
      return "embedded Python";
  }
  return {};
}
void inspect(const fs::path &base, const fs::path &p, unsigned &violations) {
  auto why = violation(base / p);
  if (!why.empty()) {
    ++violations;
    std::cout << why << '\t' << p.string() << '\n';
  }
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 3)
    throw std::runtime_error(
        "Usage: unllm-language-check {source|install|physical} ROOT");
  fs::path base = fs::canonical(argv[2]);
  unsigned violations = 0;
  if (std::string_view(argv[1]) == "source") {
    auto config = Process({"git", "-C", base, "rev-parse", "--show-toplevel"})
                      .finish(after_ms(10000));
    auto root = config.out.substr(0, config.out.find('\n'));
    if (config.exit_code || fs::canonical(root) != base)
      throw std::runtime_error("Expected the root of the checkout");
    auto index = Process({"git", "-C", base, "ls-files", "--cached", "--others",
                          "--exclude-standard", "-z"})
                     .finish(after_ms(20000));
    if (index.exit_code)
      throw std::runtime_error(index.err);
    std::istringstream paths(index.out);
    for (std::string p; std::getline(paths, p, '\0');)
      if (fs::exists(base / p) || fs::is_symlink(base / p))
        inspect(base, p, violations);
  } else if (std::string_view(argv[1]) == "install" ||
             std::string_view(argv[1]) == "physical") {
    for (fs::recursive_directory_iterator it(base), end; it != end; ++it) {
      if (it->path() == base / ".git") {
        it.disable_recursion_pending();
        continue;
      }
      if (!it->is_directory() || it->is_symlink())
        inspect(base, it->path().lexically_relative(base), violations);
    }
  } else
    throw std::runtime_error("Unknown scan mode");
  std::cerr << violations << " language-policy violations\n";
  return violations ? 1 : 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}
