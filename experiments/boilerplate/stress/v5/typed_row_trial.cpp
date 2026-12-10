// Development-only emission entry point. It does not select a catalog provider.
#include "relational_typed_projection.h"
#include "semantic_task.h"

#include <iostream>

int main(int argc, char **argv) try {
  using namespace v5;
  check(argc == 3, "Usage: v5-typed-row-trial TASK GENERATED_HEADER");
  const auto task = Json::parse(read_file(argv[1], 64 * 1024));
  check(!admitted_identity(task).null(), "Expected a confirmed typed projection task");
  validate_semantic_envelope(task);
  save(argv[2], emit_typed_row_report(task));
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
