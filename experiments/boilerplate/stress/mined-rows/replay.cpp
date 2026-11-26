// Re-run a fixed, previously saved English interpretation with a specified
// catalog.
#include "unllm/symbolic/process.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <unistd.h>
extern char **environ;
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
Json read(const fs::path &path) {
  return fs::is_regular_file(path) ? Json::parse(read_file(path)) : Json{};
}
void save(const fs::path &path, const std::string &data) {
  std::ofstream out(path);
  out.exceptions(std::ios::badbit | std::ios::failbit);
  out << data;
  out.close();
}
Json scores(const Json &report) {
  Json result = Json::object();
  for (auto &[k, v] : report["checks"].members())
    result.set(k, v["pass_"]);
  return result;
}
bool complete(const Json &s, std::size_t n) {
  if (s.size() != n)
    return false;
  for (auto &[k, v] : s.members())
    if (!v.is_boolean() || !v.flag())
      return false;
  return true;
}
void collect(const Json &v, std::set<std::string> &out) {
  if (v.is_array())
    for (auto x : v.items())
      collect(x, out);
  if (v.is_object()) {
    auto effect = v["outcome"].text();
    if (effect == "group_rows" || effect == "select_group_row" ||
        effect == "aggregate_groups")
      out.insert(effect);
    for (auto &[k, x] : v.members())
      collect(x, out);
  }
}
Json array(const std::set<std::string> &s) {
  auto out = Json::array();
  for (auto &v : s)
    out.push(Json::string(v));
  return out;
}
void env(const char *k, const std::string &v) {
  if (setenv(k, v.c_str(), 1))
    throw std::runtime_error(k);
}
void fresh_environment(const fs::path &repo, const fs::path &corpus,
                       const fs::path &bundle, const fs::path &dest,
                       const fs::path &spec, const std::string &req) {
  std::vector<std::string> stale;
  for (char **entry = environ; *entry; ++entry) {
    std::string name(*entry);
    name.resize(name.find('='));
    if (name.starts_with("BRICK_") || name.starts_with("ARCH_INSTALL_") ||
        name.starts_with("ARCH_PROGRAM_"))
      stale.push_back(name);
  }
  for (auto &k : stale)
    unsetenv(k.c_str());
  env("CORPUS_ROOT", corpus);
  env("PICKER",
      corpus / "experiments/boilerplate-B27/replay-tools/brick-picker");
  env("UDPIPE_MODEL", repo / ".state/n16-bridge-8zw8jB/tools/ewt.udpipe");
  env("BGE_DIR",
      fs::path(getenv("HOME")) / ".local/share/unllm-models/bge-small-en-v1.5");
  env("EMBEDDER", repo / "build/unllm_meaning");
  env("BRICK_COMPONENT_CATALOG", bundle);
  env("BRICK_EDITOR", "off");
  env("OFFLINE_SPEC", spec);
  env("HARD_CASE", req);
  env("XDG_STATE_HOME", dest / "isolated-state");
  env("OMP_NUM_THREADS", "1");
  env("OPENBLAS_NUM_THREADS", "1");
  auto lib = bundle / "runtime/duckdb/lib";
  if (auto override_dir = getenv("B42_RUNTIME"); override_dir && *override_dir)
    lib = fs::canonical(override_dir);
  else if (!fs::is_directory(lib))
    lib = corpus / "boilerplate/active/runtime/duckdb/lib";
  auto existing = getenv("PKG_CONFIG_PATH");
  env("PKG_CONFIG_PATH", (lib / "pkgconfig").string() +
                             (existing ? ":" + std::string(existing) : ""));
  auto stress = repo / "experiments/boilerplate/stress";
  // The replay transport supplies only the fixed interpreter answer. Every
  // other model call fails.
  env("B42_RUNTIME", lib);
  env("PATH", (stress / "offline-pipeline").string() + ":" +
                  (stress / "mined-rows/transport").string() + ":" +
                  getenv("PATH"));
}

int replay(const fs::path &work, const std::string &arm, const std::string &req,
           const fs::path &bundle, const fs::path &spec) {
  if (arm.empty() || arm == "." || arm == ".." ||
      fs::path(arm).filename() != arm)
    throw std::runtime_error("Invalid comparison arm");
  fs::path repo = UNLLM_SOURCE_DIR;
  auto stress = repo / "experiments/boilerplate/stress";
  auto suite =
      fs::canonical("/proc/self/exe").parent_path() / "brick-end-user-check";
  auto corpus = fs::canonical(getenv("CORPUS_ROOT")
                                  ? getenv("CORPUS_ROOT")
                                  : "/run/media/whisper/UNLLM_CORPUS/unllm");
  if (Process({"mountpoint", "-q", corpus.parent_path()})
          .finish(after_ms(5000))
          .exit_code)
    throw std::runtime_error("Corpus volume is offline");
  Json task;
  for (auto t : read(stress / (req.starts_with("T") ? "mined-rows/transfer.json"
                                                    : "end-user-100/gold.json"))
                    .items())
    if (t["id"].text() == req)
      task = t;
  if (!task.is_object())
    throw std::runtime_error("Unknown historical request");
  auto interpretation = read(spec);
  if (!interpretation.is_object())
    throw std::runtime_error("No saved interpretation");
  auto dest = work / arm / req, run = dest / "run",
       final = dest / "receipt.json";
  auto digest = sha256(read_file(spec)),
       manifest = sha256(read_file(bundle / "SHA256SUMS"));
  if (fs::exists(final)) {
    auto previous = read(final);
    if (previous["spec_sha256"].text() == digest &&
        previous["manifest"].text() == manifest)
      return 0;
    throw std::runtime_error("Prior receipt has different inputs");
  }
  fs::create_directories(dest.parent_path());
  if (!fs::create_directory(dest))
    throw std::runtime_error(
        "Incomplete previous run; choose a fresh arm directory");
  fresh_environment(repo, corpus, bundle, dest, spec, req);
  auto request = dest / "request.txt";
  save(request, task["prompt"].text() + "\n");
  std::vector<std::string> cmd = {"/usr/bin/bwrap",
                                  "--die-with-parent",
                                  "--unshare-net",
                                  "--unshare-pid",
                                  "--ro-bind",
                                  "/",
                                  "/",
                                  "--dev",
                                  "/dev",
                                  "--proc",
                                  "/proc",
                                  "--tmpfs",
                                  "/tmp",
                                  "--bind",
                                  dest,
                                  dest};
  for (auto &dir : fs::directory_iterator(corpus / "experiments"))
    if (dir.path().filename().string().starts_with("v5-eval-private-"))
      cmd.insert(cmd.end(), {"--tmpfs", dir.path()});
  cmd.insert(cmd.end(),
             {"--", repo / "experiments/boilerplate/integrated/run.sh", request,
              run, suite});
  auto start = std::chrono::steady_clock::now();
  bool timed = false;
  int rc = 1;
  try {
    auto p = Process(cmd).finish(after_ms(420000));
    rc = p.exit_code;
    save(dest / "runner.log", p.out + p.err);
  } catch (const ResourceLimit &e) {
    timed = true;
    save(dest / "runner.log", e.what());
  }
  auto result = read(run / "result.json"),
       resp = read(run / "calls/interpret/response.json");
  if (!timed && canonical(interpretation) != canonical(resp))
    throw std::runtime_error(
        "Saved interpretation changed; inspect runner.log");
  const auto em = read(run / "components/emission.json"),
             vocab = read(run / "vocabulary.json")["outcomes"];
  std::set<std::string> used, ops, advert;
  collect(resp, ops);
  auto uncovered = Json::array();
  for (auto provider : em["providers"].items()) {
    for (auto brick : provider["bricks"].items())
      if (brick.text().starts_with("miner_"))
        used.insert(brick.text());
    if (provider["uncovered"].size())
      uncovered.push(provider["uncovered"]);
  }
  for (auto k : {"group_rows", "aggregate_groups", "select_group_row"})
    if (vocab.contains(k))
      advert.insert(k);
  Json initial = scores(read(run / "initial-checks.json")),
       held = Json::object(), last = initial;
  auto stage = result["completed_at"].text();
  for (auto k : {"fixit", "edit"})
    if (fs::exists(run / (std::string(k) + "-checks.json")))
      last = scores(read(run / (std::string(k) + "-checks.json")));
  if (result["candidate_stage"].text(stage) == "projection_repair")
    last = scores(read(run / "projection-checks.json"));
  auto binary = run / "project/converter";
  if (fs::is_regular_file(binary) && access(binary.c_str(), X_OK) == 0) {
    auto h = dest / "held";
    fs::create_directory(h);
    auto test = Process({suite, binary, h, "held"}).finish(after_ms(45000));
    if (test.exit_code)
      throw std::runtime_error(test.err);
    save(dest / "held.json", test.out);
    held = scores(Json::parse(test.out));
  }
  if (!last.size() && fs::is_directory(run))
    for (const auto &f : fs::directory_iterator(run)) {
      auto name = f.path().filename().string();
      if (name.starts_with("arch-") && name.ends_with("-checks.json")) {
        auto candidate = scores(read(f.path()));
        if (complete(candidate, 3)) {
          last = candidate;
          break;
        }
      }
    }
  auto r = Json::object();
  r.set("request", Json::string(req));
  r.set("arm", Json::string(arm));
  r.set("rc", Json::number(rc));
  r.set("status", Json::string(timed           ? "time_budget"
                               : stage.empty() ? "runner_error"
                                               : stage));
  r.set("spec_sha256", Json::string(digest));
  r.set("manifest", Json::string(manifest));
  r.set("seconds", Json::real(std::chrono::duration<double>(
                                  std::chrono::steady_clock::now() - start)
                                  .count()));
  auto five = complete(last, 3) && complete(held, 2);
  r.set("five", Json::boolean(five));
  r.set("accepted", Json::boolean(result["passed"].flag()));
  r.set("verified", Json::boolean(result["passed"].flag() && five));
  r.set("initial", initial);
  r.set("held", held);
  r.set("editor",
        Json::boolean(fs::is_regular_file(run / "calls/edit/prompt.txt")));
  r.set("interpreted", Json::boolean(resp.is_object()));
  r.set("advertised", array(advert));
  r.set("requested", array(ops));
  r.set("emitted", array(used));
  r.set("gaps", em["gaps"]);
  r.set("uncovered", uncovered);
  r.set("interpreter",
        resp.is_object()
            ? Json::string(fs::canonical(run / "calls/interpret/response.json")
                               .parent_path()
                               .filename())
            : Json{});
  r.set("interpret_model", Json{});
  r.set("edit_model", Json{});
  r.set("whole_function", Json::boolean(false));
  if (fs::exists(run / "projection-checks.json"))
    r.set("projection", scores(read(run / "projection-checks.json")));
  save(dest / "receipt.tmp", r.dump() + "\n");
  fs::rename(dest / "receipt.tmp", final);
  return 0;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 6)
    throw std::runtime_error(
        "Usage: brick-row-replay WORK ARM REQUEST_ID BUNDLE SUPPLIED_JSON");
  return replay(fs::absolute(argv[1]), argv[2], argv[3], fs::canonical(argv[4]),
                fs::canonical(argv[5]));
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
