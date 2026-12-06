#pragma once
#include "bulk_acceptance.h"

namespace v5::relational_reference {
using namespace bulk_acceptance;

struct Operation {
  std::string id, function, section, result, comparison;
  std::vector<std::string> types, domains;
  Json descriptor;
};

using Operations = std::map<std::string, Operation>;
Operations read_operations(const Json &policy);
Json cases_for(const Operations &operations, const Json &fresh);
Json normalize_value(const Json &value, const std::string &type, const std::string &comparison);
Json alias_review(const Json &reference);
Json wire_observations(const Json &reference, const std::string &pin, const Json &evidence);
Json postgres(const Json &policy, const Operations &operations, const Json &cases, const fs::path &root,
              std::uint64_t seed = 0);
Json postgres_inside(const Json &work);
Json migration(const Json &reference, const std::string &pin);
Json compare(const Json &reference, const std::string &pin, const Json &observed);
} // namespace v5::relational_reference
