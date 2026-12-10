#pragma once

#include "unllm/symbolic/common.h"
#include <map>
#include <stop_token>

namespace unllm::native::experiment {
Json file_format_role_evidence(const std::string &quote, const std::filesystem::path &resources);
bool ace_file_format_source_conflicts(const std::string &quote, const std::string &field);

// Evidence for one active draft. The existing eight-entry cache still bounds
// reuse across drafts. Scope access never shares a JSON object across threads.
using DraftFormatRoles = std::map<std::string, std::string>;
bool ace_format_roles_enabled();

class DraftFormatRoleScope {
public:
  explicit DraftFormatRoleScope(DraftFormatRoles &roles, std::stop_token stop = {});
  ~DraftFormatRoleScope();
  DraftFormatRoleScope(const DraftFormatRoleScope &) = delete;
  DraftFormatRoleScope &operator=(const DraftFormatRoleScope &) = delete;

private:
  friend bool ace_file_format_source_conflicts(const std::string &, const std::string &);
  DraftFormatRoles &roles_;
  std::stop_token stop_;
  DraftFormatRoleScope *previous_;
};
} // namespace unllm::native::experiment
