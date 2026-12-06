#pragma once

#include "transfer_support.h"
#include <map>

namespace v5 {
struct StandardProgramEvidence {
  Json source;
  Json census;
  Json native_parts;
  std::map<std::string, Json> linked;
  std::map<std::string, Json> requests, responses;
  std::vector<std::string> registry;
  bool development = false;
};

StandardProgramEvidence read_standard_program_evidence(const Json &source, bool development = false);
Json verify_standard_program_part(const StandardProgramEvidence &evidence, const Json &declaration);
Json verify_standard_predicate_scope(const StandardProgramEvidence &evidence, const Json &declaration, const Json &part);
} // namespace v5
