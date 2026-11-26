// Independent bookmark-list fixtures for the GIR admission and transfer
// experiment.
#include "unllm/symbolic/process.h"
#include <fstream>
#include <iostream>
using namespace unllm::native;
namespace fs = std::filesystem;
struct Case {
  std::string name, data;
  const char *expected;
};
int main(int argc, char **argv) try {
  const char *family = getenv("LEARNING_CASE");
  if (argc != 3 || !family)
    throw std::runtime_error(
        "Usage: set LEARNING_CASE=create|transfer and pass PROGRAM OUTPUT_DIR");
  std::vector<Case> cases;
  if (std::string_view(family) == "create") {
    cases = {
        {"order",
         "# bookmarks\r\nhttps://a/one\r\nfile:///b\nhttps://a/one\nhttps://z/",
         R"(["https://z/","https://a/one","file:///b","https://a/one"])"},
        {"comments", "# first\n\n# second\r\n", "[]"},
        {"escaped", "file:///a%20b\nhttps://b/#fragment",
         R"(["https://b/#fragment","file:///a%20b"])"}};
  } else if (std::string_view(family) == "transfer") {
    cases = {
        {"lengths",
         "file:///x\r\n# ignore this long comment\r\nhttps://a/b\nfile:///x",
         "[9,11,9]"},
        {"escaped", "\nhttps://x/%20\nfile:///ab#c", "[13,12]"},
        {"empty", "", "[]"}};
  } else
    throw std::runtime_error("Unknown learning suite");
  cases.push_back({"missing", "", nullptr});
  cases.push_back({"embedded-nul", std::string("file:///a\0bad", 13), nullptr});
  auto checks = Json::object();
  auto program = fs::canonical(argv[1]), dir = fs::canonical(argv[2]);
  for (auto &c : cases) {
    auto work = dir / c.name;
    if (!fs::create_directory(work))
      throw std::runtime_error("Check directory exists: " + work.string());
    if (c.name != "missing") {
      std::ofstream f(work / "source", std::ios::binary);
      f.exceptions(std::ios::badbit | std::ios::failbit);
      f << c.data;
      f.close();
    }
    auto rc = Process({"bwrap",
                       "--die-with-parent",
                       "--unshare-all",
                       "--ro-bind",
                       "/usr",
                       "/usr",
                       "--symlink",
                       "usr/lib",
                       "/lib",
                       "--symlink",
                       "usr/lib",
                       "/lib64",
                       "--ro-bind",
                       program,
                       "/prog",
                       "--bind",
                       work,
                       "/work",
                       "--chdir",
                       "/work",
                       "/prog",
                       "source",
                       "dest"})
                  .finish(after_ms(10000))
                  .exit_code;
    bool ok = rc > 0 && rc < 126 && !fs::exists(work / "dest");
    if (c.expected) {
      ok = rc == 0 && !fs::is_symlink(work / "dest") &&
           fs::is_regular_file(work / "dest");
      if (ok)
        try {
          ok = canonical(Json::parse(read_file(work / "dest"))) ==
               canonical(Json::parse(c.expected));
        } catch (const std::exception &) {
          ok = false;
        }
    }
    auto verdict = Json::object();
    verdict.set("pass_", Json::boolean(ok));
    checks.set(c.name, verdict);
  }
  auto result = Json::object();
  result.set("checks", checks);
  std::cout << result.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
