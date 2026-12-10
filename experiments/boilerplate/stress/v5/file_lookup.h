#pragma once

#include "relational_emission.h"
#include "relational_reader_lookup.h"

namespace v5 {
inline Json file_lookup_decision(const std::string &pin, const Json &operation) {
  auto decision = Json::object();
  for (const auto *field : {"eligible", "considered", "unrecognized"})
    decision.set(field, Json::array());
  decision.set("search_complete", Json::boolean(false));
  decision.set("package", Json::string(pin));
  if (!operation.null()) decision.set("required_operation", operation);
  return decision;
}

inline Json lookup_relational_file(const binding_admission::Package &package,
                                   const Json &task, const Json &profile, Json decision) {
  if (task["input_type"].text() == sqlite_relation_media)
    return lookup_relational_reader(package, task, decision);
  return lookup_lf_row_pipeline(package, task, profile, decision);
}
} // namespace v5
