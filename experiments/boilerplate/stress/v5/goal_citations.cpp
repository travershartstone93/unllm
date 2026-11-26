// H5a provenance check for the requirement/derivation portion of a G1 draft.
#include "goal_citation_validation.h"
#include <iostream>

using namespace unllm::native;
int main() try {
  auto result =
      experiment::check_citations(Json::parse(read_file("/dev/stdin", 512 * 1024)));
  std::cout << canonical(result) << '\n';
  return result["status"].text() == "located" ? 0 : 2;
} catch (const std::exception &e) {
  auto result = Json::object();
  result.set("schema", Json::string("unllm.goal-citations/1"));
  result.set("status", Json::string("invalid"));
  result.set("reason", Json::string(e.what()));
  result.set("admitted", Json::boolean(false));
  std::cout << canonical(result) << '\n';
  return 2;
}
