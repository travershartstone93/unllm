// Fixed development oracle. Only input/output requirements enter the resolver.
#include "transfer_support.h"
#include <QByteArray>
#include <iostream>
#include <set>
using namespace v5;
namespace {
Json task(const Json &input, const Json &output) {
  auto t = Json::object();
  t.set("version", Json::string("unllm.semantic-task/1"));
  t.set("input", input);
  t.set("output", output);
  t.set("input_type", Json::string("text/plain"));
  t.set("output_type", Json::string("application/json"));
  t.set("parameters", Json::object());
  return t;
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 6, "Usage: v5-measurement-transfer PACKAGE PIN FIXTURE "
                   "NEW_DIRECTORY reference|legacy-reference|projected");
  auto pkg = fs::canonical(argv[1]), dir = fs::absolute(argv[4]),
       bin = fs::canonical("/proc/self/exe").parent_path();
  auto bundle = pkg / "bundle";
  std::string mode = argv[5];
  check(mode == "reference" || mode == "legacy-reference" ||
            mode == "projected",
        "Unknown arm");
  if (mode == "legacy-reference") {
    bundle = pkg;
    verify_bundle_files(bundle, argv[2]);
  } else
    verify_bundle(pkg, argv[2]);
  check(fs::create_directory(dir), "Use a fresh directory");
  auto fixture = Json::parse(read_file(argv[3])), summary = Json::object(),
       programs = Json::array(), controls = Json::object();
  check(fixture["protocol"].text() == "unllm.measurement-transfer/1",
        "Unknown fixture");
  check(fixture["goals"].is_array() && fixture["goals"].size() >= 1 &&
            fixture["goals"].size() <= 2 && fixture["fixtures"].is_array() &&
            fixture["fixtures"].size() > 0,
        "Expected one or two goals and at least one fixture");
  auto providers =
      Json::parse(read_file(bundle / "providers/contracts.json"))["providers"];
  for (size_t i = 0; i < fixture["goals"].size(); ++i) {
    auto g = fixture["goals"].at(i);
    auto work = dir / std::to_string(i);
    fs::create_directory(work);
    auto t = task(fixture["input"], g["output"]);
    save(work / "task.json", canonical(t));
    const auto project = work / "build";
    const auto id = required_text(g, "reference_binding");
    if (mode != "projected") {
      fs::create_directory(project);
      auto choices = Json::array();
      for (auto p : providers.items())
        if (p["id"].text() == id)
          choices.push(p);
      check(choices.size() == 1, "Unknown reference binding");
      auto plan =
          emit(bundle, bin, project, t["input_type"].text(),
               t["output_type"].text(), required_text(choices.at(0), "effect"),
               t["parameters"], choices)["providers"]
              .at(0);
      check(plan["status"].text() == "complete", "Incomplete reference plan");
      compile(bundle, project, plan);
    } else {
      run({bin / "v5-semantic-build", "build", pkg, argv[2], work / "task.json",
           project});
      auto decision = Json::parse(read_file(project / "decision.json"));
      check(decision["status"].text() == "selected" &&
                decision["eligible"].at(0)["id"].text() == id,
            "Wrong binding");
    }
    auto observed = Json::array();
    size_t n = 0;
    for (auto probe : fixture["fixtures"].items()) {
      auto c = work / std::to_string(n++);
      fs::create_directory(c);
      check(probe.contains("file") != probe.contains("file_hex") &&
                probe["expected"].is_array() &&
                probe["expected"].size() == fixture["goals"].size(),
            "Incomplete fixture");
      auto data = probe["file"].text();
      if (probe.contains("file_hex")) {
        auto hex = required_text(probe, "file_hex");
        auto bytes = QByteArray::fromHex(QByteArray::fromStdString(hex));
        check(bytes.toHex().toStdString() == hex, "Invalid fixture bytes");
        data = bytes.toStdString();
      } else
        check(probe["file"].is_string(), "Expected a text fixture");
      auto output = Json::parse(execute(project / "program", c, data));
      check(canonical(output) == canonical(probe["expected"].at(i)),
            "Wrong output on " + probe["name"].text());
      observed.push(output);
    }
    auto result = Json::object();
    result.set("binding", Json::string(id));
    result.set("observed", observed);
    result.set("program", Json::string(sha256(read_file(project / "program"))));
    programs.push(result);
  }
  // Substitutions include a coincident case, so an oracle using only that case
  // would miss the fault.
  auto differing = Json::array(), coincident = Json::array();
  if (programs.size() == 2) {
    for (size_t i = 0; i < fixture["fixtures"].size(); ++i) {
      bool same = canonical(programs.at(0)["observed"].at(i)) ==
                  canonical(programs.at(1)["observed"].at(i));
      (same ? coincident : differing).push(fixture["fixtures"].at(i)["name"]);
    }
    check(differing.size() && coincident.size(),
          "Fixture cannot distinguish both controls");
  }
  if (mode == "projected") {
    for (auto query : fixture["queries"].items()) {
      auto name = required_text(query, "name");
      auto work = dir / std::to_string(controls.size() + programs.size());
      fs::create_directory(work);
      auto t = task(query.contains("input") ? query["input"] : fixture["input"],
                    query["output"]);
      save(work / "task.json", canonical(t));
      auto a = Json::parse(run({bin / "v5-semantic-build", "resolve", pkg,
                                argv[2], work / "task.json"}));
      save(work / "decision.json", canonical(a));
      std::set<std::string> got, want;
      for (auto p : a["eligible"].items())
        got.insert(required_text(p, "id"));
      for (auto p : query["eligible"].items())
        want.insert(p.text());
      auto status = query["status"].text(want.size() == 1 ? "selected"
                                         : want.empty()   ? "incompatible"
                                                          : "ambiguous");
      check(got == want && a["status"].text() == status,
            "Unexpected decision on " + name + ": " + canonical(a));
      if (status != "selected") {
        auto call = Process({bin / "v5-semantic-build", "build", pkg, argv[2],
                             work / "task.json", work / "build"})
                        .finish(after_ms(10000));
        check(call.exit_code == 2 && !fs::exists(work / "build/program"),
              "Unresolved goal produced a program");
      }
      controls.set(name, Json::string(status));
    }
  }
  summary.set("arm", Json::string(mode));
  summary.set("fixture", Json::string(digest(fixture)));
  summary.set("package", Json::string(argv[2]));
  summary.set("programs", programs);
  summary.set("controls", controls);
  summary.set("substitution_detected", differing);
  summary.set("substitution_coincides", coincident);
  save(dir / "summary.json", canonical(summary));
  // The test has now consumed each executable. Keep source, inputs, outputs
  // and executable digests; direct build commands still deliver the program.
  for (size_t i = 0; i < programs.size(); ++i)
    fs::remove(dir / std::to_string(i) / "build/program");
  std::cout << programs.size() << " programs x " << fixture["fixtures"].size()
            << " fixtures; " << controls.size() << " selection controls\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
