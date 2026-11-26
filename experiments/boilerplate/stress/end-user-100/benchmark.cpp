// Execute frozen English requests, preserving model usage and independent held
// checks.
#include "benchmark.h"
#include <QDateTime>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace unllm::native;
namespace hard_suite {
Json read(const fs::path &p, Json fallback) {
  return fs::is_regular_file(p) && fs::file_size(p)
             ? Json::parse(read_file(p, 128 * 1024 * 1024))
             : fallback;
}
void save(const fs::path &p, const std::string &data) {
  QSaveFile f(QString::fromStdString(p.string()));
  if (!f.open(QIODevice::WriteOnly) ||
      f.write(data.data(), data.size()) != static_cast<qint64>(data.size()) ||
      !f.commit())
    throw std::runtime_error("Cannot save " + p.string());
}
std::string trim(std::string s) {
  auto start = s.find_first_not_of(" \n\t\r");
  return start == s.npos
             ? ""
             : s.substr(start, s.find_last_not_of(" \n\t\r") - start + 1);
}
Json scores(const Json &report) {
  auto bits = Json::object();
  for (auto &[k, v] : report["checks"].members())
    bits.set(k, v["pass_"]);
  return bits;
}
bool passed(const Json &bits) {
  if (!bits.size())
    return false;
  for (auto &[k, b] : bits.members())
    if (!b.is_boolean() || !b.flag())
      return false;
  return true;
}
Json delivered_checks(const Json &checks, const Json &verdict) {
  if (verdict["candidate_stage"].text(verdict["completed_at"].text()) ==
      "projection_repair")
    return checks["projection"];
  for (auto k : {"edit", "fixit", "initial"})
    if (checks.contains(k))
      return checks[k];
  return {};
}
Json observed_calls(const fs::path &run) {
  auto out = Json::array();
  std::map<std::pair<std::string, std::string>, fs::path> attempts;
  if (!fs::is_directory(run / "calls"))
    return out;
  for (auto &stage : fs::directory_iterator(run / "calls")) {
    auto dir = stage.path() / "attempts";
    if (!fs::is_directory(dir))
      continue;
    for (auto &attempt : fs::directory_iterator(dir))
      if (fs::is_regular_file(attempt.path() / "model.txt"))
        attempts[{stage.path().filename(), attempt.path().filename()}] =
            attempt.path();
  }
  for (auto &[key, p] : attempts) {
    auto c = Json::object(), tokens = Json::array(), errors = Json::array();
    std::ifstream file(p / "events.jsonl");
    for (std::string line; std::getline(file, line);) {
      Json e;
      try {
        e = Json::parse(line);
      } catch (...) {
        continue;
      }
      if (e["type"].text() == "error")
        errors.push(Json::string(
            e["error"]["type"].text(e["error"]["name"].text("error"))));
      if (e["type"].text() == "step_finish" && e["part"]["tokens"].is_object())
        tokens.push(e["part"]["tokens"]);
    }
    c.set("stage", Json::string(key.first));
    c.set("attempt", Json::number(std::stoi(key.second)));
    c.set("model", Json::string(trim(read_file(p / "model.txt"))));
    c.set("response", Json::boolean(fs::is_regular_file(p / "response.json") &&
                                    fs::file_size(p / "response.json")));
    c.set("errors", errors);
    c.set("tokens", tokens);
    out.push(c);
  }
  return out;
}
namespace {
std::string stamp() {
  return QDateTime::currentDateTimeUtc()
      .toString(Qt::ISODate)
      .replace("Z", "+00:00")
      .toStdString();
}
void env(const std::string &k, const fs::path &v) {
  if (setenv(k.c_str(), v.c_str(), 1))
    throw std::runtime_error("Cannot set " + k);
}
std::string checked(const std::vector<std::string> &cmd,
                    const fs::path &cwd = {}) {
  auto p = Process(cmd, cwd).finish(after_ms(60000));
  if (p.exit_code)
    throw std::runtime_error(cmd.front() + ": " + p.err);
  return p.out;
}
int execute(const Json &task, const fs::path &out, const fs::path &evaluator) {
  auto id = required_text(task, "id");
  env("HARD_CASE", id);
  auto dest = out / id, run = dest / "run";
  if (fs::exists(dest / "receipt.json")) {
    if (read_file(dest / "english.txt") != task["prompt"].text() + "\n")
      throw std::runtime_error("Existing request has different text");
    return 0;
  }
  bool fresh = fs::create_directory(dest);
  auto request = dest / "english.txt";
  auto begin = stamp();
  bool timed = false;
  Json exit_code;
  double seconds = 0;
  if (fresh) {
    save(request, task["prompt"].text() + "\n");
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::string> cmd = {"flock",
                                    "-n",
                                    "-F",
                                    dest / ".runner.lock",
                                    "bash",
                                    "-c",
                                    R"(exec "$1" "$2" "$3" "$4" >"$5" 2>&1)",
                                    "benchmark",
                                    runner,
                                    request,
                                    run,
                                    evaluator,
                                    dest / "runner.log"};
    try {
      exit_code = Json::number(Process(cmd).finish(after_ms(420000)).exit_code);
    } catch (const ResourceLimit &) {
      timed = true;
    }
    seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
            .count();
  } else {
    if (read_file(request) != task["prompt"].text() + "\n")
      throw std::runtime_error("Cannot adopt a different request");
    // Never resubmit on resume. A native runner holds the lock through exec.
    // Older runners have no lock, so also check the exact process arguments.
    int fd = open((dest / ".runner.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC,
                  0600);
    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) < 0)
      throw std::runtime_error("Existing runner is still working on " + id);
    for (const auto &proc : fs::directory_iterator("/proc")) {
      std::ifstream in(proc.path() / "cmdline", std::ios::binary);
      std::string shell, script, input, folder;
      if (std::getline(in, shell, '\0') && std::getline(in, script, '\0') &&
          std::getline(in, input, '\0') && std::getline(in, folder, '\0') &&
          script == runner && input == request && folder == run)
        throw std::runtime_error("Historical runner is still working on " + id);
    }
    const auto start =
        QFileInfo(QString::fromStdString(request)).lastModified().toUTC();
    auto end = start;
    for (auto name : {"result.json", "steps.jsonl"})
      if (fs::is_regular_file(run / name))
        end = std::max(end, QFileInfo(QString::fromStdString(run / name))
                                .lastModified()
                                .toUTC());
    begin = start.toString(Qt::ISODate).replace("Z", "+00:00").toStdString();
    seconds = start.msecsTo(end) / 1000.0;
    // The worker releases fd on exit, after the atomic receipt write.
  }
  auto result = read(run / "result.json");
  auto stage = result["completed_at"].text();
  if (stage.empty()) {
    stage = "no_stage";
    std::ifstream steps(run / "steps.jsonl");
    for (std::string line; std::getline(steps, line);)
      stage = Json::parse(line)["stage"].text(stage);
  }
  auto checks = Json::object();
  if (fs::is_directory(run))
    for (auto &f : fs::directory_iterator(run)) {
      auto name = f.path().filename().string();
      if (name.ends_with("-checks.json"))
        checks.set(name.substr(0, name.size() - 12), scores(read(f.path())));
    }
  auto held = Json::object();
  auto candidate = run / "project/converter";
  if (fs::is_regular_file(candidate) && access(candidate.c_str(), X_OK) == 0) {
    auto h = dest / "held";
    if (!fs::create_directory(h)) {
      QTemporaryDir unique(QString::fromStdString(dest / "held-replay-XXXXXX"));
      if (!unique.isValid())
        throw std::runtime_error("Cannot preserve held replay");
      unique.setAutoRemove(false);
      h = unique.path().toStdString();
    }
    auto data = Json::parse(checked({evaluator, candidate, h, "held"}));
    if (!fs::exists(dest / "held-checks.json"))
      save(dest / "held-checks.json", data.dump() + "\n");
    else {
      save(h / "replay-checks.json", data.dump() + "\n");
      if (canonical(scores(read(dest / "held-checks.json"))) !=
          canonical(scores(data)))
        throw std::runtime_error(
            "Held replay disagrees with the saved verdicts");
    }
    held = scores(data);
  }
  bool edited = fs::exists(run / "calls/edit/prompt.txt");
  std::string category;
  if (timed)
    category = "time_budget";
  else if (result["passed"].flag()) {
    if (!held.size())
      category = "unverified_delivery";
    else if (!passed(held))
      category = "wrong_delivery";
    else if (edited)
      category = "passed_after_edit";
    else if (stage == "official_arch")
      category = "passed_package";
    else if (stage == "compiler_fixit")
      category = "passed_compiler_fix";
    else if (stage == "projection_repair")
      category = "passed_projection_repair";
    else
      category = "passed_first_build";
  } else if (stage == "requires_verification")
    category = "withheld";
  else if (stage == "clarify")
    category = "clarification";
  else if (stage == "edit_response_failed" ||
           stage == "interpret_response_failed")
    category = "no_usable_hosted_response";
  else
    category = result.contains("completed_at") ? "unsolved" : "runner_error";
  auto row = Json::object();
  row.set("id", task["id"]);
  row.set("family", task["family"]);
  row.set("start", Json::string(begin));
  row.set("seconds", Json::real(std::round(seconds * 10) / 10));
  row.set("exit_code", exit_code);
  row.set("result", Json::string(category));
  row.set("pipeline_stage", Json::string(stage));
  row.set("editor", Json::boolean(edited));
  row.set("initial",
          checks.contains("initial") ? checks["initial"] : Json::object());
  row.set("checks", checks);
  row.set("held", held);
  row.set("calls", observed_calls(run));
  save(dest / "receipt.json", row.dump() + "\n");
  std::cout << id << " " << category << " " << stage << std::endl;
  return 0;
}
int batch(int argc, char **argv) {
  if (argc < 3)
    throw std::runtime_error(
        "Usage: brick-hard-benchmark run OUTPUT [--jobs N] [--catalog PATH "
        "--digest SHA256] [--editor off] [--case H001 ...]");
  auto corpus = fs::canonical(getenv("CORPUS_ROOT")
                                  ? getenv("CORPUS_ROOT")
                                  : "/run/media/whisper/UNLLM_CORPUS/unllm");
  auto out = fs::weakly_canonical(fs::absolute(argv[2])),
       cat = corpus / "experiments/boilerplate-B32-FObAiR/release-101";
  if (out.lexically_relative(corpus / "experiments").empty() ||
      !out.string().starts_with((corpus / "experiments").string() + "/"))
    throw std::runtime_error(
        "Choose an experiment directory on the configured corpus volume");
  bool grounded = std::string_view(argv[1]) == "grounded";
  int jobs = grounded ? 1 : 3;
  std::string pin, editor;
  std::string mode;
  const std::map<std::string, std::string> features{
      {"row_choice", "BRICK_ROW_CHOICE"},
      {"predicate_scope", "BRICK_PREDICATE_SCOPE"},
      {"source_words", "BRICK_SOURCE_WORDS"},
      {"report_values", "BRICK_REPORT_VALUES"},
      {"rank_ties", "BRICK_RANK_TIES"}};
  std::set<std::string> enabled;
  std::vector<std::string> ordered;
  bool custom = false;
  std::set<std::string> requested;
  for (int i = 3; i < argc;) {
    std::string opt = argv[i++];
    auto feature = opt.starts_with("--") ? opt.substr(2) : "";
    std::replace(feature.begin(), feature.end(), '-', '_');
    if (grounded && features.contains(feature)) {
      enabled.insert(feature);
      continue;
    }
    if (i >= argc)
      throw std::runtime_error("Missing option value");
    std::string v = argv[i++];
    if (opt == "--jobs")
      jobs = std::stoi(v);
    else if (opt == "--catalog") {
      cat = fs::canonical(v);
      custom = true;
    } else if (opt == "--digest")
      pin = v;
    else if (opt == "--mode" && grounded)
      mode = v;
    else if (opt == "--editor" && v == "off")
      editor = v;
    else if (opt == "--case") {
      if (!requested.insert(v).second)
        throw std::runtime_error("Duplicate case");
      ordered.push_back(v);
    } else
      throw std::runtime_error("Unknown option " + opt);
  }
  if (jobs < 1 || jobs > 3)
    throw std::runtime_error("Concurrency must be 1–3");
  auto digest = sha256(read_file(cat / "SHA256SUMS"));
  if ((custom && pin.empty()) || (!pin.empty() && digest != pin) ||
      (!custom && !fs::equivalent(cat, corpus / "boilerplate/active")))
    throw std::runtime_error("Catalog does not match the pinned experiment");
  checked({"sha256sum", "--quiet", "--check", "SHA256SUMS"}, cat);
  checked({"sha256sum", "--quiet", "--check", "freeze-native.sha256"}, suite);
  std::vector<std::string> stale;
  for (char **v = environ; *v; ++v) {
    std::string k(*v);
    k.resize(k.find('='));
    if (k.starts_with("BRICK_") || k.starts_with("ARCH_INSTALL_") ||
        k.starts_with("ARCH_PROGRAM_"))
      stale.push_back(k);
  }
  for (auto &k : stale)
    unsetenv(k.c_str());
  env("CORPUS_ROOT", corpus);
  env("BRICK_COMPONENT_CATALOG", cat);
  auto effective = Json::object();
  if (grounded) {
    if (!custom || requested.empty())
      throw std::runtime_error(
          "Grounded replay requires a catalog, digest and cases");
    if (enabled.contains("report_values") || enabled.contains("source_words"))
      enabled.insert("predicate_scope");
    if (enabled.contains("predicate_scope") || enabled.contains("rank_ties"))
      enabled.insert("row_choice");
    if (mode.empty())
      mode = enabled.empty() ? "production" : "grounded";
    if (mode != "grounded" && mode != "production" && mode != "legacy")
      throw std::runtime_error("Unknown grounded replay mode");
    if (!enabled.empty() && mode != "grounded")
      throw std::runtime_error("Feature switches require grounded mode");
    editor = "off";
    auto toggle = mode == "legacy" ? "0" : "1";
    if (mode != "production")
      env("BRICK_GROUNDED_REPORT", toggle);
    effective.set("grounded_reports", Json::string(toggle));
    effective.set("catalog", Json::string(cat));
    effective.set("manifest", Json::string(digest));
    effective.set("editor", Json::string(editor));
    for (auto &[name, variable] : features) {
      if (mode != "production")
        env(variable, enabled.contains(name) ? "1" : "0");
      if (mode == "production" || enabled.contains(name))
        effective.set(name, Json::boolean(true));
    }
  }
  if (!editor.empty())
    env("BRICK_EDITOR", editor);
  env("PICKER",
      corpus / "experiments/boilerplate-B27/replay-tools/brick-picker");
  env("EMBEDDER", repo / "build/unllm_meaning");
  env("UDPIPE_MODEL", repo / ".state/n16-bridge-8zw8jB/tools/ewt.udpipe");
  env("BGE_DIR",
      fs::path(getenv("HOME")) / ".local/share/unllm-models/bge-small-en-v1.5");
  env("OMP_NUM_THREADS", "1");
  env("OPENBLAS_NUM_THREADS", "1");
  std::vector<Json> selected;
  for (auto &t : read(suite / "gold.json").items())
    if (requested.empty() || requested.contains(t["id"].text()))
      selected.push_back(t);
  if (!requested.empty() && selected.size() != requested.size())
    throw std::runtime_error("Unknown case");
  std::sort(selected.begin(), selected.end(), [](auto &a, auto &b) {
    auto order = [](auto &x) {
      int n = std::stoi(x["id"].text().substr(1)) - 1;
      return std::pair{n % 10, n};
    };
    return order(a) < order(b);
  });
  fs::create_directories(out);
  int lock = open((out / ".benchmark.lock").c_str(),
                  O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) < 0)
    throw std::runtime_error("Benchmark already has a supervisor");
  auto freeze = sha256(read_file(suite / "freeze-native.sha256"));
  auto hashes = Json::object();
  for (const auto &f : fs::directory_iterator(runner.parent_path()))
    if (f.is_regular_file())
      hashes.set(f.path().filename(),
                 Json::string(sha256(read_file(f.path()))));
  const auto evaluator =
      repo / "experiments/boilerplate/stress/grounded-reports/check.sh";
  const auto evaluator_hash = sha256(read_file(evaluator));
  const auto planner_hash = sha256(
      read_file(repo / "build/native/brick-provider-plan", 128 * 1024 * 1024));
  auto config = read(out / "config.json");
  if (!config.null()) {
    if (config["manifest"].text() != digest ||
        config["freeze_sha256"].text() != freeze ||
        config["editor"].text() != editor ||
        canonical(config["working_pipeline_sha256"]) != canonical(hashes) ||
        config["planner_sha256"].text() != planner_hash ||
        config["checker_sha256"].text() != evaluator_hash ||
        canonical(config["effective"]) != canonical(effective))
      throw std::runtime_error("Cannot resume with different benchmark inputs");
  } else {
    config = Json::object();
    config.set("start", Json::string(stamp()));
    config.set("catalog", Json::string(cat));
    config.set("manifest", Json::string(digest));
    config.set("freeze_sha256", Json::string(freeze));
    config.set("editor", Json::string(editor));
    config.set("jobs", Json::number(jobs));
    config.set("request_budget_seconds", Json::number(420));
    config.set(
        "production_head",
        Json::string(trim(checked({"git", "-C", repo, "rev-parse", "HEAD"}))));
    config.set("working_pipeline_sha256", hashes);
    config.set("effective", effective);
    config.set("planner_sha256", Json::string(planner_hash));
    config.set("checker_sha256", Json::string(evaluator_hash));
    save(out / "config.json", config.dump() + "\n");
  }
  if (grounded) {
    auto protocol = Json::object(), ids = Json::array();
    for (auto &id : ordered)
      ids.push(Json::string(id));
    protocol.set("cases", ids);
    protocol.set("effective", effective);
    protocol.set("cohort", Json::string("historical development"));
    protocol.set("planner_hash", Json::string(planner_hash));
    protocol.set("pipeline_hashes", hashes);
    protocol.set("test_hash", Json::string(evaluator_hash));
    protocol.set("suite_hash", Json::string(freeze));
    protocol.set("head", config["production_head"]);
    if (fs::exists(out / "protocol.json") &&
        canonical(read(out / "protocol.json")) != canonical(protocol))
      throw std::runtime_error("Grounded replay protocol changed");
    save(out / "protocol.json", protocol.dump() + "\n");
  }
  fs::create_directories(out / "cooldowns");
  env("HARD_QUOTA_CACHE", out / "cooldowns");
  env("HARD_OPENCODE_BIN", trim(checked({"sh", "-c", "command -v opencode"})));
  env("PATH", (suite / "transport").string() + ":" + getenv("PATH"));
  checked({suite / "transport/opencode", "--seed", out});
  size_t next = 0;
  int active = 0, failures = 0;
  while (next < selected.size() || active) {
    while (next < selected.size() && active < jobs) {
      auto child = fork();
      if (child < 0)
        throw std::runtime_error("Cannot fork benchmark worker");
      if (!child) {
        try {
          _exit(execute(selected[next], out, evaluator));
        } catch (const std::exception &e) {
          std::cerr << e.what() << std::endl;
          _exit(1);
        }
      }
      ++next;
      ++active;
    }
    int status;
    while (wait(&status) < 0)
      if (errno != EINTR)
        throw std::runtime_error("Lost worker");
    --active;
    if (!WIFEXITED(status) || WEXITSTATUS(status))
      ++failures;
  }
  if (grounded && !failures) {
    auto rows = Json::array();
    for (auto &id : ordered) {
      auto actual = read(out / id / "run/planning-config.json");
      if (canonical(actual) != canonical(effective))
        throw std::runtime_error(
            id + ": effective pipeline configuration differs from protocol");
      rows.push(read(out / id / "receipt.json"));
    }
    save(out / "results.json", rows.dump() + "\n");
  }
  return failures ? 1 : 0;
}
} // namespace
} // namespace hard_suite
int main(int argc, char **argv) try {
  using namespace hard_suite;
  if (argc >= 2 && (std::string_view(argv[1]) == "run" ||
                    std::string_view(argv[1]) == "grounded"))
    return batch(argc, argv);
  if (argc != 4)
    throw std::runtime_error(
        "Usage: brick-hard-benchmark {report|audit} RAW NEW_OUTPUT_DIRECTORY");
  auto raw = fs::canonical(argv[2]), out = fs::absolute(argv[3]);
  if (!fs::create_directory(out))
    throw std::runtime_error("Use a fresh output directory");
  if (std::string_view(argv[1]) == "report")
    report(raw, out);
  else if (std::string_view(argv[1]) == "audit")
    audit(raw, out);
  else
    throw std::runtime_error("Unknown command");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
