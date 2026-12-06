#include "frame_inventory_support.h"
#include "package_record.h"

#include <iostream>

using namespace v5;

int main(int argc, char **argv) try {
  check(argc == 7, "Usage: v5-frame-inventory RETURN SHA CATALOG SHA TASK NEW_DIRECTORY");
  const auto authority = pinned_json(argv[1], argv[2]);
  const auto task = Json::parse(read_file(argv[5], 65536));
  return build_frame_inventory(fs::canonical(argv[3]), argv[4], task,
                               fs::absolute(argv[6]), authority, argv[2]);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
