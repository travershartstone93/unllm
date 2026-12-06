#pragma once

#include "transfer_support.h"

namespace v5 {
inline bool frame_inventory_task(const Json &task) {
  return task["schema"].text() == "unllm.frame-inventory-task/1";
}

void validate_frame_inventory(const Json &task);
int build_frame_inventory(const fs::path &package, const std::string &catalog_pin,
                          const Json &task, const fs::path &directory, const Json &authority,
                          const std::string &authority_pin, const fs::path &material = {},
                          const Json &union_return = {});
} // namespace v5
