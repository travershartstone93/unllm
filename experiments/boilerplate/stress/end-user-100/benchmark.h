#pragma once
#include "unllm/symbolic/process.h"
#include <filesystem>
namespace hard_suite {
namespace fs = std::filesystem;
using unllm::native::Json;
inline const fs::path repo = UNLLM_SOURCE_DIR;
inline const fs::path suite =
    repo / "experiments/boilerplate/stress/end-user-100";
inline const fs::path runner =
    repo / "experiments/boilerplate/integrated/run.sh";
Json read(const fs::path &p, Json fallback = {});
void save(const fs::path &p, const std::string &data);
Json scores(const Json &checks);
Json delivered_checks(const Json &checks, const Json &verdict);
bool passed(const Json &bits);
std::string trim(std::string s);
Json observed_calls(const fs::path &run);
void report(const fs::path &raw, const fs::path &out);
void audit(const fs::path &raw, const fs::path &out);
} // namespace hard_suite
