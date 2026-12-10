#pragma once
#include "unllm/symbolic/process.h"
namespace v5 {
using namespace unllm::native;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;
inline const Args transfer_packages{"Qt6Core", "json-c", "pugixml"};
inline constexpr char default_file_driver[] =
    "#include \"component.hpp\"\nint main(int n,char**v){if(n!=3)return "
    "2;try{component_0(v[1],v[2]);}catch(...){return 1;}}\n";
struct BuildPackageExclusion {
  std::string name;
  Json obligations;
};
struct VerifiedFileProvider {
  Json binding;
  Json component;
  std::string implementation;
};
void check(bool ok, const std::string &why);
void save(const fs::path &, const std::string &);
std::string run(const Args &, const fs::path &dir = {});
void verify_bundle(const fs::path &package, const std::string &pin);
void verify_bundle_files(const fs::path &bundle,
                         const std::string &checksum_pin);
Json emit(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
          const std::string &input, const std::string &output,
          const std::string &effect, const Json &params,
          const Json &candidates);
Json emit_requirements(const fs::path &bundle, const fs::path &bin,
                       const fs::path &dir, const std::string &input,
                       const std::string &output, const Json &goal,
                       const Json &candidates,
                       const std::string &excluded_binding = {},
                       const std::string &required_writer = {},
                       bool integration_ir = false,
                       bool use_legacy_connectors = true,
                       const VerifiedFileProvider *added_provider = nullptr);
inline Json emit_requirements(const fs::path &bundle, const fs::path &bin,
                              const fs::path &dir, const std::string &input,
                              const std::string &output, const Json &goal,
                              const Json &candidates, const std::string &excluded_binding,
                              const std::string &required_writer, bool integration_ir,
                              const VerifiedFileProvider *added_provider) {
  return emit_requirements(bundle, bin, dir, input, output, goal, candidates,
                           excluded_binding, required_writer, integration_ir, true, added_provider);
}
void compile(
    const fs::path &bundle, const fs::path &dir, const Json &plan,
    const std::string &driver = default_file_driver,
    const Args &project_packages = transfer_packages,
    const Args &compile_options = {}, Deadline deadline = Deadline::max(),
    const BuildPackageExclusion &exclusion = {},
    const VerifiedFileProvider *added_provider = nullptr,
    const std::string &explicit_compiler = {});
std::string execute(const fs::path &program, const fs::path &case_dir,
                    const std::string &data);
std::string execute(const fs::path &program, const fs::path &case_dir,
                    const std::string &data, Deadline deadline, bool sanitized,
                    bool (*cancelled)() = nullptr);
} // namespace v5
