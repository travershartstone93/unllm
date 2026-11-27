// Invoke the entry point with only source and draft. Retain expectations here.
#include "unllm/symbolic/process.h"
#include <iostream>
using namespace unllm::native;
namespace {
struct CitationMismatch : std::runtime_error {
  using std::runtime_error::runtime_error;
};
}
int main(int argc, char **argv) try {
  if (argc != 3)
    throw Unsupported("Usage: goal-citation-checks COMMAND FIXTURES");
  auto protocol = Json::parse(read_file(argv[2])), results = Json::object();
  if (protocol["protocol"].text() != "unllm.goal-citation-development/1")
    throw Unsupported("Unknown fixture");
  for (auto c : protocol["cases"].items()) {
    const auto name = required_text(c, "name"),
               status = required_text(c, "status");
    auto goal = Json::parse(R"({"version":1,"kind":"application_goal"})");
    goal.set("requirements", c["requirements"]);
    goal.set("derived", c.contains("derived") ? c["derived"] : Json::array());
    auto input = Json::object();
    input.set("request", c["text"]);
    input.set("goal", goal);
    auto deadline = after_ms(5000);
    Process child({argv[1]});
    child.write(canonical(input), deadline);
    auto p = child.finish(deadline);
    if (p.exit_code != 0 && p.exit_code != 2)
      throw std::runtime_error(name + " citation runner failed: " + p.err);
    auto got = Json::parse(p.out);
    if (p.exit_code != (status == "located" ? 0 : 2) ||
        got["status"].text() != status || !got["admitted"].is_boolean() ||
        got["admitted"].flag())
      throw CitationMismatch(name + " unexpected result: " + p.out);
    if (c.contains("unquoted") &&
        got["unquoted"].size() != size_t(c["unquoted"].integer()))
      throw CitationMismatch(name + " incorrect unquoted regions");
    if (c.contains("span")) {
      auto want = c["span"];
      auto found = got["locations"][want["id"].text()];
      if (canonical(found["begin"]) != canonical(want["begin"]) ||
          canonical(found["end"]) != canonical(want["end"]))
        throw CitationMismatch(name + " bad UTF-8 offsets: " + p.out);
    }
    results.set(name, got);
  }
  std::cout << canonical(results) << '\n';
  return 0;
} catch (const CitationMismatch &e) {
  std::cerr << e.what() << '\n';
  return 3;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
