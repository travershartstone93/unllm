// Fixed typed H1 controls through the production provider planner and native
// compiler.
#include "unllm/symbolic/process.h"
#include <fstream>
#include <iostream>
#include <sstream>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
using Args = std::vector<std::string>;
void check(bool ok, const std::string &why) {
  if (!ok)
    throw std::runtime_error(why);
}
void save(const fs::path &p, const std::string &s) {
  std::ofstream f(p, std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f << s;
  f.close();
}
std::string run(const Args &args, const fs::path &dir = {}) {
  auto r = Process(args, dir).finish(after_ms(60000));
  check(!r.exit_code, args.front() + ": " + r.err);
  return r.out;
}
struct Probe {
  std::string input, output, in_port, out_port, goal, data, want;
  Json params;
};
void exercise(const Probe &p, const fs::path &pkg, const std::string &pin,
              const fs::path &out, const fs::path &bin) {
  const fs::path repo = UNLLM_SOURCE_DIR, bundle = pkg / "bundle";
  auto goal = Json::object();
  goal.set("outcome", Json::string(p.goal));
  goal.set("parameters", p.params);
  goal.set("uncovered", Json::array());
  auto goals = Json::object();
  goals.set("r", goal);
  auto role = Json::parse(R"({"id":"r","content":"whole","multiple":false})");
  role.set("output_type", Json::string(p.output));
  role.set("requirement", goal);
  auto roles = Json::array();
  roles.push(role);
  auto spec = Json::object();
  spec.set("input_type", Json::string(p.input));
  spec.set("roles", roles);
  for (bool negative : {false, true}) {
    auto dir = out / (p.goal + (negative ? "-unknown" : "-observed"));
    check(fs::create_directory(dir), "Use a fresh run directory");
    auto candidates = Json::parse(
        run({bin / "v5-contract-lookup", pkg, pin, p.in_port, p.out_port,
             "invariants", negative ? "concurrency" : "postconditions"}));
    check(candidates.size() == (negative ? 0u : 1u),
          "Unexpected qualified shortlist");
    save(dir / "candidates.json", candidates.dump());
    // Retain all ordinary wires. Only transformation availability varies
    // between the arms.
    auto catalog = Json::parse(read_file(bundle / "providers/contracts.json"));
    auto providers = Json::array();
    for (auto &row : catalog["providers"].items())
      if (row["effect"].null())
        providers.push(row);
    for (auto &row : candidates.items())
      providers.push(row);
    catalog.set("providers", providers);
    save(dir / "contracts.json", catalog.dump());
    save(dir / "requirements.json", goals.dump());
    save(dir / "response.json", spec.dump());
    save(dir / "route.json", R"({"rows":[{"role":"r","bound":false}]})");
    save(dir / "picks.json", "[]");
    auto planned = Json::parse(run(
        {bin / "brick-provider-plan", repo, bin / "unllm_logic_worker",
         dir / "contracts.json", bundle / "components.json", dir / "picks.json",
         dir / "response.json", dir / "route.json", dir / "requirements.json"},
        dir));
    save(dir / "emission.json", planned.dump());
    auto plans = planned["providers"];
    bool complete =
        plans.size() == 1 && plans.at(0)["status"].text() == "complete";
    check(complete != negative, "Unexpected planner decision");
    if (negative)
      continue;
    const auto &plan = plans.at(0);
    save(dir / "component.hpp", required_text(plan, "source"));
    save(dir / "main.cpp",
         "#include \"component.hpp\"\nint main(int n,char**v){if(n!=3)return "
         "2;try{component_0(v[1],v[2]);}catch(...){return 1;}}\n");
    auto flags = run(
        {"pkg-config", "--cflags", "--libs", "Qt6Core", "json-c", "pugixml"});
    Args compile = {"c++",
                    "-std=c++17",
                    "-fPIC",
                    "-I" + (bundle / "providers").string(),
                    "-I" + (bundle / "headers").string(),
                    "main.cpp",
                    "-o",
                    "program"};
    std::istringstream parts(flags);
    for (std::string s; parts >> s;)
      compile.push_back(s);
    run(compile, dir);
    save(dir / "input", p.data);
    fs::create_directory(dir / "output");
    run({"bwrap",         "--unshare-all", "--die-with-parent",
         "--clearenv",    "--ro-bind",     "/usr",
         "/usr",          "--symlink",     "usr/lib",
         "/lib",          "--symlink",     "usr/lib",
         "/lib64",        "--dev",         "/dev",
         "--tmpfs",       "/tmp",          "--ro-bind",
         dir / "program", "/program",      "--ro-bind",
         dir / "input",   "/input",        "--bind",
         dir / "output",  "/out",          "--chdir",
         "/out",          "/program",      "/input",
         "/out/actual"});
    const auto actual = read_file(dir / "output/actual");
    check(p.output == "application/json"
              ? canonical(Json::parse(actual)) == canonical(Json::parse(p.want))
              : actual == p.want,
          "Transfer output differs");
    std::cout << p.goal << " passed; binary "
              << sha256(read_file(dir / "program")) << '\n';
  }
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-contract-transfer PACKAGE PIN NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]),
             bin = fs::canonical("/proc/self/exe").parent_path(),
             out = fs::absolute(argv[3]);
  check(fs::create_directory(out), "Use a fresh output directory");
  auto manifest_bytes = read_file(pkg / "manifest.json");
  check(sha256(manifest_bytes) == argv[2], "Staged manifest hash mismatch");
  auto manifest = Json::parse(manifest_bytes);
  const auto bundle = pkg / "bundle";
  check(sha256(read_file(bundle / "SHA256SUMS")) ==
            required_text(manifest, "bundle_sha256"),
        "Provider bundle generation differs from the staged manifest");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, bundle);
  exercise({"text/plain", "text/plain", "strings", "strings",
            "reverse_record_bytes", "abb\nbat\nbat\n", "bba\ntab\ntab\n",
            Json::object()},
           pkg, argv[2], out, bin);
  exercise({"text/tab-separated-values", "application/json", "rows", "integers",
            "number_option_prefix",
            "ignored\tINF\nA\t+8\nB\t.0\nC\t--\nD\t3kg\n", "[1,0,1,0,1]",
            Json::parse(R"({"column_1":1})")},
           pkg, argv[2], out, bin);
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
