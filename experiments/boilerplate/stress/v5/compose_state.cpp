// H2 experiment: separate catalog qualification, behavioral search and
// emission.
#include "package_record.h"
#include "state_policy.h"
#include "transfer_support.h"
#include <charconv>
#include <iostream>
#include <set>
#include <sstream>
using namespace v5;
namespace st = state_synthesis;
namespace {
const fs::path source = UNLLM_SOURCE_DIR,
               domain = source / "experiments/boilerplate/stress/v5";
constexpr char bundle_pin[] =
    "436db92629463daee559de2cbbc1c81519e12306d5bf01cc6d2883f3140e779c";
std::string literal(const std::string &s) {
  constexpr char digits[] = "0123456789abcdef";
  std::string text = "\"";
  for (unsigned char c : s) {
    text += "\\x";
    text += digits[c >> 4];
    text += digits[c & 15];
  }
  return text + "\"";
}
void stage_file(const fs::path &from, const fs::path &to) {
  fs::create_directories(to.parent_path());
  check(fs::copy_file(from, to), "Could not stage " + from.string());
}
void compile_cpp(const fs::path &dir, const std::string &src,
                 const std::string &out) {
  run({"c++", "-std=c++17", "-O1", "-I.", src, "-ljson-c", "-o", out}, dir);
}
struct CatalogMethods {
  st::Methods methods;
  Json spec;
};
CatalogMethods schema(const Json &iface) {
  auto names = Json::object();
  st::Methods m;
  auto descriptors = iface["methods"].members();
  std::sort(descriptors.begin(), descriptors.end(),
            [](const auto &a, const auto &b) { return a.first < b.first; });
  for (const auto &[id, method] : descriptors) {
    auto arg = required_text(method, "parameter"),
         result = required_text(method, "result");
    if (arg == "value" && result == "bool") {
      names.set("b" + std::to_string(m.boolean.size()), Json::string(id));
      m.boolean.push_back(id);
    } else if (arg == "none" && result == "optional") {
      names.set("n" + std::to_string(m.optional.size()), Json::string(id));
      m.optional.push_back(id);
    }
  }
  auto artifact = Json::parse(
      R"({"kind":"header","filename":"collection.hpp","class_name":"Collection","value_type":"string","uncovered":[]})");
  artifact.set("methods", names);
  auto spec = Json::object();
  spec.set("artifact", artifact);
  return {m, spec};
}
Json method_table(const st::Methods &m) {
  auto j = Json::object();
  for (auto [key, ops] :
       {std::pair{"boolean", m.boolean}, std::pair{"optional", m.optional}}) {
    auto a = Json::array();
    for (auto &id : ops)
      a.push(Json::string(id));
    j.set(key, a);
  }
  return j;
}
std::string worker_source(const st::Methods &m) {
  std::ostringstream cpp;
  cpp << "#include \"collection.hpp\"\n#include \"state_search.h\"\nint "
         "main(int argc,char**argv){\n"
         "state_synthesis::Calls<Collection> ops;\n";
  for (auto [key, ops] :
       {std::pair{"boolean", m.boolean}, std::pair{"optional", m.optional}}) {
    for (size_t i = 0; i < ops.size(); ++i)
      cpp << "ops.names." << key << ".push_back(" << literal(ops[i])
          << "); ops." << key << ".push_back(&Collection::"
          << (std::string(key) == "boolean" ? "b" : "n") << i << ");\n";
  }
  cpp << "return state_synthesis::run_search(argc,argv,ops);}\n";
  return cpp.str();
}
int prepare(const fs::path &pkg, const std::string &pin, const fs::path &dir,
            const fs::path &bin, const std::string &excluded) {
  auto manifest = pinned_json(pkg / "manifest.json", pin);
  check(required_text(manifest, "bundle_sha256") == bundle_pin,
        "Unreviewed executable bundle");
  verify_bundle_files(pkg / "bundle", bundle_pin);
  auto result = Json::object();
  result.set("catalog", Json::string(pin));
  auto view = manifest["interfaces"]["library_class"];
  auto contracts = Json::array();
  if (!view.null()) {
    check(view["version"].text() == "unllm.library-class/1" &&
              view["contracts"].text() == "class-contracts.json",
          "Unknown class view");
    contracts =
        pinned_json(pkg / "class-contracts.json",
                    required_text(manifest["files"], "class-contracts.json"));
  }
  auto eligible = Json::array();
  CatalogMethods chosen;
  std::string selected_id;
  for (auto c : contracts.items()) {
    const auto id = required_text(c, "provider_id");
    const auto iface = c["interface"];
    if (id == excluded ||
        c["claims"]["state_protocol"]["status"].text() != "observed" ||
        iface["value_types"]["string"].text() != "std::string" ||
        c["qualification"]["level"].text() != "ordinary-header-tested")
      continue;
    auto s = schema(iface);
    if (s.methods.boolean.empty() || s.methods.optional.empty())
      continue;
    check(s.methods.boolean.size() <= 4 && s.methods.optional.size() <= 2,
          "Class exceeds bounded signature vocabulary");
    save(dir / "candidate-spec.json", canonical(s.spec));
    auto qualified =
        Json::parse(run({bin / "v5-class-lookup", pkg, pin,
                         dir / "candidate-spec.json", "state_protocol"}));
    bool joined = false;
    for (auto q : qualified.items())
      if (q.text() == id)
        joined = true;
    check(joined, "Qualified canonical class missing from projected lookup");
    auto header = required_text(c["source"], "header");
    check(required_text(c["source"], "implementation_sha256") ==
              required_text(manifest["files"], "bundle/" + header),
          "Stale class implementation");
    chosen = s;
    selected_id = id;
    eligible.push(Json::string(id));
  }
  result.set("eligible", eligible);
  if (eligible.size() != 1) {
    result.set("status",
               Json::string(eligible.size() ? "ambiguous_provider"
                                            : "missing_qualified_provider"));
    save(dir / "decision.json", canonical(result));
    return 2;
  }
  save(dir / "eligible.json", canonical(eligible));
  save(dir / "picks.json", "[]");
  save(dir / "spec.json", canonical(chosen.spec));
  auto emission = Json::parse(
      run({bin / "brick-header-emit", pkg / "bundle", dir / "spec.json",
           dir / "picks.json", dir / "eligible.json"}));
  check(emission["brick"].text() == selected_id &&
            emission["filename"].text() == "collection.hpp" &&
            emission["uncovered"].is_array() && !emission["uncovered"].size(),
        "Wrong or incomplete class materialization");
  save(dir / "collection.hpp", required_text(emission, "source"));
  for (const auto *header : {"state_search.h", "state_policy.h", "state_io.h"})
    stage_file(domain / header, dir / header);
  stage_file(source / "include/unllm/json.h", dir / "unllm/json.h");
  save(dir / "probe.cpp", worker_source(chosen.methods));
  compile_cpp(dir, "probe.cpp", "probe");
  auto files = Json::object();
  for (auto name :
       {"collection.hpp", "state_io.h", "state_policy.h", "state_search.h",
        "unllm/json.h", "probe.cpp", "probe", "spec.json", "eligible.json"})
    files.set(name, Json::string(sha256(read_file(dir / name))));
  result.set("schema", Json::string("unllm.state-search-pilot/1"));
  result.set("files", files);
  result.set("methods", method_table(chosen.methods));
  save(dir / "runtime.json", canonical(result));
  std::cout << sha256(read_file(dir / "runtime.json")) << '\n';
  return 0;
}
std::string application_source(const st::Policy &p,
                               const st::Interface &events) {
  std::ostringstream body;
  body << "#include \"state_io.h\"\n#include \"collection.hpp\"\n#include "
          "<map>\nusing namespace state_io;\nstruct Application {\n"
       << (p.collection_per_owner
               ? "std::map<std::string,Collection> collections;"
               : "Collection collection;")
       << "\n"
       << (p.flag_per_owner ? "std::map<std::string,bool> flags;"
                            : "bool flag=false;")
       << "\nJ step(const Step &s) {\n";
  if (p.flag_per_owner)
    body << "auto &flag=flags[s.owner];\n";
  body << "switch(s.event){\n";
  for (size_t i = 0; i < events.size(); ++i) {
    const auto h = p.handlers.at(i);
    const auto kind = events[i].signature;
    body << "case " << i << ": {\n";
    if (kind == st::Signature::unit_ack) {
      if (h.write != st::Write::keep)
        body << "flag=" << (h.write == st::Write::set ? "true" : "false")
             << ";\n";
      body << "return J();\n";
    } else {
      const bool boolean = kind == st::Signature::value_bool;
      if (h.guard != st::Guard::always)
        body << "if(" << (h.guard == st::Guard::if_clear ? "flag" : "!flag")
             << ") return " << (boolean ? "J::boolean(false)" : "J()") << ";\n";
      const auto receiver =
          p.collection_per_owner ? "collections[s.owner]" : "collection";
      if (boolean)
        body << "return J::boolean(" << receiver << ".b" << h.method
             << "(s.value));\n";
      else
        body << "auto item=" << receiver << ".n" << h.method
             << "(); return item?J::string(*item):J();\n";
    }
    body << "}\n";
  }
  body << "}throw std::runtime_error(\"Unknown event\");}};\nint main(int "
          "argc,char **argv){return run_file<Application>(argc,argv,{\n";
  for (const auto &e : events) {
    const auto k = e.signature == st::Signature::unit_ack     ? "unit_ack"
                   : e.signature == st::Signature::value_bool ? "value_bool"
                                                              : "unit_optional";
    body << "{" << literal(e.id) << ", Signature::" << k << "},\n";
  }
  body << "});}\n";
  return body.str();
}
unsigned limit(const std::string &s) {
  unsigned n = 0;
  auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
  check(ec == std::errc{} && ptr == s.data() + s.size() && n && n <= 16384,
        "Invalid search budget");
  return n;
}
int construct(const std::string &mode, const fs::path &runtime,
              const std::string &pin, const fs::path &goal_file,
              const fs::path &dir, unsigned budget, const fs::path &plan,
              const fs::path &answer) {
  auto rt = pinned_json(runtime / "runtime.json", pin);
  check(rt["schema"].text() == "unllm.state-search-pilot/1",
        "Unsupported preparation");
  auto files = rt["files"];
  for (auto name : {"probe", "collection.hpp", "state_io.h", "unllm/json.h"})
    check(sha256(read_file(runtime / name)) == required_text(files, name),
          "Runtime file mismatch");
  st::Methods m;
  for (auto id : rt["methods"]["boolean"].items())
    m.boolean.push_back(id.text());
  for (auto id : rt["methods"]["optional"].items())
    m.optional.push_back(id.text());
  auto report = Json::object();
  report.set("runtime", Json::string(pin));
  report.set("catalog", rt["catalog"]);
  report.set("arm", Json::string(answer.empty() ? mode : "guided"));
  auto finish = [&](const char *status) {
    report.set("status", Json::string(status));
    save(dir / "decision.json", canonical(report));
    std::cout << status << '\n';
    return 2;
  };
  auto j = Json::parse(read_file(goal_file, 1024 * 1024));
  report.set("goal_sha256", Json::string(digest(j)));
  save(dir / "goal.json", canonical(j));
  st::Goal goal;
  try {
    goal = st::goal_from(j);
  } catch (const std::runtime_error &e) {
    report.set("reason", Json::string(e.what()));
    return finish("unsupported_goal");
  }
  Json chosen;
  if (mode == "search") {
    auto req = Json::object();
    req.set("goal", j);
    req.set("budget", Json::number(budget));
    auto probe = [&](const char *name) {
      auto work = dir / name;
      fs::create_directory(work);
      return Json::parse(execute(runtime / "probe", work, canonical(req)));
    };
    auto found = probe("search");
    report.set("search", found);
    if (found["status"].text() == "ambiguous") {
      const auto witness = found["witness"];
      auto question = Json::object(), alternatives = Json::array();
      alternatives.push(witness["first"]);
      alternatives.push(witness["second"]);
      question.set("example_outputs", alternatives);
      question.set("goal_sha256", report["goal_sha256"]);
      question.set("runtime_sha256", Json::string(pin));
      question.set("initial_state", Json::string("fresh"));
      question.set("ask", Json::string("last_output"));
      question.set("input", witness["input"]);
      const auto hash = digest(question);
      report.set("question_sha256", Json::string(hash));
      save(dir / "question.json", canonical(question));
      if (!answer.empty()) {
        Json reply;
        try {
          reply = Json::parse(read_file(answer, 4096));
          st::keys(reply, {"question_sha256", "answer"});
          check(required_text(reply, "question_sha256") == hash,
                "Answer belongs to a different question");
          st::append_answer(goal, witness["input"], reply["answer"]);
        } catch (const std::exception &e) {
          report.set("reason", Json::string(e.what()));
          return finish("invalid_clarification");
        }
        save(dir / "answer.json", canonical(reply));
        report.set("answer_sha256", Json::string(digest(reply)));
        auto clarified = Json::object();
        clarified.set("input", witness["input"]);
        clarified.set("answer", reply["answer"]);
        req.set("clarification", clarified);
        found = probe("after-answer");
        report.set("after_answer", found);
      }
    } else if (!answer.empty()) {
      return finish("unexpected_clarification");
    }
    if (found["status"].text() != "selected")
      return finish(required_text(found, "status").c_str());
    chosen = found["policy"];
  } else
    chosen = Json::parse(read_file(plan, 32768));
  auto policy = st::policy_from(chosen, goal.events, m);
  auto app = dir / "application";
  fs::create_directory(app);
  for (auto file : {"state_io.h", "collection.hpp", "unllm/json.h"})
    stage_file(runtime / file, app / file);
  save(app / "main.cpp", application_source(policy, goal.events));
  compile_cpp(app, "main.cpp", "candidate");
  report.set("selected", chosen);
  report.set("source_sha256",
             Json::string(sha256(read_file(app / "main.cpp"))));
  auto outputs = Json::array();
  for (size_t i = 0; i < goal.traces.size(); ++i) {
    auto steps = Json::array();
    for (auto &obs : goal.traces[i]) {
      auto event = Json::array();
      event.push(Json::string(obs.input.owner));
      event.push(Json::string(goal.events[obs.input.event].id));
      event.push(goal.events[obs.input.event].signature ==
                         st::Signature::value_bool
                     ? Json::string(obs.input.value)
                     : Json());
      steps.push(event);
    }
    auto work = dir / ("trace-" + std::to_string(i));
    fs::create_directory(work);
    auto actual =
        Json::parse(execute(app / "candidate", work, canonical(steps)));
    bool matched = actual.is_array() && actual.size() == steps.size();
    for (size_t k = 0; matched && k < steps.size(); ++k) {
      const auto &obs = goal.traces[i][k];
      if (obs.observed)
        matched = actual.at(k).dump() == obs.expected.dump();
    }
    if (!matched) {
      report.set("failed_trace", Json::number(i));
      return finish("public_trace_mismatch");
    }
    outputs.push(Json::string(digest(actual)));
  }
  report.set("public_outputs", outputs);
  report.set("executable_sha256",
             Json::string(sha256(read_file(app / "candidate"))));
  report.set("status", Json::string("built"));
  save(dir / "decision.json", canonical(report));
  fs::rename(app / "candidate", dir / "program");
  std::cout << "built\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc >= 5,
        "Usage: v5-compose-state prepare PACKAGE PIN NEW_DIR "
        "[--exclude ID] | search RUNTIME PIN GOAL NEW_DIR [--budget "
        "N | --answer FILE] | physical RUNTIME PIN GOAL NEW_DIR --plan FILE");
  std::string mode = argv[1];
  if (mode == "prepare") {
    check(argc == 5 || (argc == 7 && std::string(argv[5]) == "--exclude"),
          "Invalid preparation arguments");
    auto dir = fs::absolute(argv[4]);
    check(fs::create_directory(dir), "Use a fresh preparation directory");
    return prepare(fs::canonical(argv[2]), argv[3], dir,
                   fs::canonical("/proc/self/exe").parent_path(),
                   argc == 7 ? argv[6] : "");
  }
  bool physical =
      mode == "physical" && argc == 8 && std::string(argv[6]) == "--plan";
  std::string option = argc == 8 ? argv[6] : "";
  bool search = mode == "search" &&
                (argc == 6 ||
                 (argc == 8 && (option == "--budget" || option == "--answer")));
  check(physical || search, "Invalid construction arguments");
  auto dir = fs::absolute(argv[5]);
  check(fs::create_directory(dir), "Use a fresh construction directory");
  return construct(mode, fs::canonical(argv[2]), argv[3], argv[4], dir,
                   option == "--budget" ? limit(argv[7]) : 16384,
                   physical ? argv[7] : "",
                   option == "--answer" ? argv[7] : "");
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
