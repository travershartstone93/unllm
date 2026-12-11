#pragma once
#include "transfer_support.h"

namespace v5::binding_admission { struct Package; }

namespace v5 {
inline constexpr auto boxed_goal_version = "unllm.boxed-formula-goal/1";
inline constexpr auto boxed_profile = "openformula-boxed-file/1";
inline constexpr auto boxed_bindings_version = "unllm.boxed-formula-bindings/1";

void validate_boxed_goal(const Json &goal);
Json verify_boxed_terminal_scope(const Json &descriptor, const Json &candidate, const Json &binding);
Json boxed_runtime_pins(const binding_admission::Package &package);
Json resolve_boxed_formula(const fs::path &root, const std::string &pin, const Json &goal, bool development = false);
int build_boxed_formula(const fs::path &root, const std::string &pin, const Json &goal,
                        const fs::path &work, const fs::path &tools, bool development = false);
std::string boxed_formula_driver(const Json &signature);
std::string boxed_formula_shape(const Json &signature);
bool boxed_formula_equal(const Json &left, const Json &right, double relative_tolerance = 0);
double boxed_formula_tolerance(const Json &integration);
Args boxed_formula_runtime(const fs::path &root, const std::string &pin, const Json &integration);
} // namespace v5
