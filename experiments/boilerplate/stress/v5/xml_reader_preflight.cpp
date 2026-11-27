#include "harness_sandbox.h"
#include "job_files.h"
#include "qualified_binding_view.h"
#include <iostream>

namespace {
using namespace v5;
using namespace v5::binding_admission;

std::string id(const Json &value) {
  const auto name = required_text(value, "id");
  check(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") == name.npos,
        "Invalid XML trial identity");
  return name;
}

Json check_matrix(const Package &catalog, const Package &stage, const Json &row,
                  const Json &parameters, const std::string &parent_pin,
                  const std::string &active_pin, const std::string &runtime_pin) {
  const auto record = qualified_binding(catalog, stage, row, parent_pin, active_pin, parameters);
  const auto name = id(row);
  check(stage.json("environment.json")["pugixml_sha256"].text() == runtime_pin,
        "XPath runtime differs from the archived evidence");
  const auto integration = stage.json("integration.json");
  const auto trials = integration["trials"], invalid = integration["invalid_parameters"];
  const auto programs = stage.json("tested-programs.json")["programs_sha256"];
  check(trials.is_array() && trials.size() > 0 && trials.size() <= 16 &&
            invalid.is_array() && invalid.size() == 3, "Invalid XPath evidence matrix");
  std::set<std::string> selectors;
  std::size_t file_checks = 0;
  for (std::size_t i = 0; i < trials.size(); ++i) {
    const auto trial = trials.at(i);
    const auto selector = required_text(trial, "xpath");
    const auto staged = trial["staged"], baseline = trial["baseline"], chain = staged["chain"];
    check(selector.find('\0') == selector.npos && selectors.insert(selector).second &&
              chain.is_array() && chain.size() == 2 && chain.at(0).text() == name &&
              chain.at(1).text() == "write_texts" && canonical(baseline) == canonical(staged) &&
              staged["program_sha256"].text() == required_text(programs, "staged-" + std::to_string(i)) &&
              staged["cases"].is_array() && staged["cases"].size() > 0 &&
              trial["removed_gaps"]["r"].text().starts_with("No provider chain for requested outcomes:"),
          "Unbound XPath trial: " + name);
    file_checks += staged["cases"].size();
  }
  for (const auto &entry : invalid.items())
    check(entry["errors"]["r"].text().starts_with(name + ".xpath expects \"text\""),
          "Malformed archived XPath parameter control");
  return object({{"binding", record}, {"archived_selectors", Json::number(trials.size())},
                 {"archived_file_checks", Json::number(file_checks)}});
}

Json run_probe(const fs::path &program, const fs::path &dir, const Json &probe,
               const Json &document, const std::string &binding) {
  const auto expected = probe["expected"];
  const bool observe = probe["observe"].flag();
  check(observe || expected.contains(binding), "Missing independent XML oracle");
  auto observations = Json::array();
  for (const bool existing : {false, true}) {
    const auto work = dir / (existing ? "existing" : "absent");
    fs::create_directories(work / "xml");
    fs::create_directory(work / "out");
    if (document.is_string()) save(work / "xml/input", document.text());
    const auto destination = work / "out/result";
    constexpr auto sentinel = "unchanged\n";
    if (existing) save(destination, sentinel);
    auto args = harness_sandbox_base();
    args.insert(args.end(), {"--ro-bind", program, "/program", "--ro-bind", work / "xml", "/xml",
                             "--bind", work / "out", "/out", "--", "/program", "/xml/input", "/out/result"});
    const auto result = Process(args).finish(after_ms(10000));
    const auto failure = expected[binding].null();
    check(observe ? result.exit_code == 0 || result.exit_code == 1 : result.exit_code == (failure ? 1 : 0),
          "Unexpected XML probe exit: " + binding + "/" + id(probe) + ": " + result.err);
    Json value;
    if (result.exit_code == 0) {
      value = Json::parse(read_file(destination, 65536));
      check(value.is_array() && (observe || canonical(value) == canonical(expected[binding])),
            "Unexpected XML output: " + binding + "/" + id(probe));
    } else {
      check(existing ? read_file(destination) == sentinel : !fs::exists(destination),
            "XML refusal modified the destination");
    }
    observations.push(object({{"existing_destination", Json::boolean(existing)},
                              {"exit", Json::number(result.exit_code)}, {"value", value}}));
  }
  return observations;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-xml-reader-preflight CORPUS_MOUNT FIXTURE NEW_DIRECTORY");
  const auto corpus = fs::canonical(argv[1]) / "unllm";
  const auto work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh XML preflight directory on the corpus volume");
  const auto bytes = read_file(argv[2], 65536);
  const auto fixture = Json::parse(bytes);
  check(fixture["schema"].text() == "unllm.xml-reader-preflight-cases/1", "Wrong XML fixture schema");
  const auto catalog = open_package(corpus, fixture["catalog"]);
  const auto catalog_pin = required_text(fixture["catalog"], "sha256");
  const auto parent_pin = required_text(fixture, "qualification_parent_sha256");
  const auto active = corpus / "boilerplate/active/SHA256SUMS";
  const auto active_pin = file_pin(active);
  verify_bundle(catalog.root, catalog_pin);
  const auto bundle = catalog.root / "bundle", bin = fs::canonical("/proc/self/exe").parent_path();
  const auto contract_book = catalog.json("bundle/providers/contracts.json");
  const auto rows = contract_book["providers"], writer = exact_row(rows, "id", "write_texts");
  const auto writer_proof = open_package(corpus, fixture["legacy_writer"]);
  const auto writer_domain = writer_proof.json("domain.json");
  check(writer_proof.manifest["schema"].text() == "unllm.scoped-file-evidence/1" &&
            writer_proof.manifest["catalog_sha256"].text() == parent_pin &&
            writer_domain["raw_binding_sha256"].text() == digest(writer) &&
            writer_domain["quantifier"].text() == "each_record" &&
            canonical(writer_domain["all_of"]) == canonical(Json::parse(
                R"([{"id":"valid_utf8","value":true},{"id":"max_bytes_inclusive","value":2147483647}])")),
        "Unbound legacy XML test writer");

  const QualifiedBindingView view(catalog);
  const PinnedDatabase index(catalog.root / "contracts.sqlite", catalog.pin("contracts.sqlite"));
  const auto typed = Json::parse(R"({"xpath":"text"})");
  const auto runtime = fs::canonical("/usr/lib/libpugixml.so.1");
  const auto runtime_pin = file_pin(runtime);
  auto evidence = Json::object(), matrix = Json::object(), controls = Json::object();
  std::vector<fs::path> releases;
  for (const auto &ref : fixture["readers"].items()) {
    const auto name = id(ref);
    const auto row = exact_row(rows, "id", name);
    check(!evidence.contains(name) && row["from"].text() == "in:application/xml" &&
              row["to"].text() == "strings" &&
              canonical(contract_book["outcomes"][name]["parameters"]) == canonical(typed),
          "Expected an exact typed XML reader");
    const auto stage = open_package(corpus, ref);
    evidence.set(name, check_matrix(catalog, stage, row, typed, parent_pin, active_pin, runtime_pin));
    check(view.select(index.get(), rows, name, "in:application/xml", "strings", {}).null(),
          "Typed reader escaped into the parameter-free lookup");
    auto pool = Json::array();
    pool.push(row);
    pool.push(writer);
    auto without = Json::array();
    without.push(writer);
    const auto plan = [&](const fs::path &dir, const Json &parameters, const Json &choices) {
      check(fs::create_directories(dir), "Use a fresh XML plan directory");
      auto goal = object({{"outcome", Json::string(name)}, {"parameters", parameters}, {"uncovered", Json::array()}});
      return emit_requirements(bundle, bin, dir, "application/xml", "application/json",
                               goal, choices, {}, {}, false, false);
    };
    auto refused = Json::object();
    for (const auto &[label, literal] : {std::pair{"missing", "{}"}, {"integer", R"({"xpath":7})"}, {"wrong_key", R"({"selector":"/manifest/bay"})"}}) {
      const auto result = plan(work / name / label, Json::parse(literal), pool);
      const auto error = required_text(result["interpretation_errors"], "r");
      check(result["providers"].size() == 0 && error.starts_with(name + ".xpath expects \"text\""),
            "Ordinary planner accepted an invalid XPath parameter binding");
      refused.set(label, Json::string(error));
    }
    const auto removed = plan(work / name / "removed", Json::parse(R"({"xpath":"/manifest/bay"})"), without);
    check(removed["providers"].size() == 0 &&
              removed["gaps"]["r"].text().starts_with("No provider chain for requested outcomes:"),
          "Removing the XML reader still allowed delivery");
    refused.set("removed", removed["gaps"]["r"]);
    controls.set(name, refused);

    auto selected = Json::object();
    for (const auto &entry : fixture["selectors"].items()) {
      const auto name_in_matrix = id(entry);
      const auto xpath = required_text(entry, "xpath");
      const auto dir = work / name / name_in_matrix;
      const auto result = plan(dir, object({{"xpath", entry["xpath"]}}), pool);
      check(result["providers"].size() == 1, "XPath text did not reach ordinary emission: " + name);
      const auto emitted = result["providers"].at(0), steps = emitted["plan"]["steps"];
      check(emitted["status"].text() == "complete" && emitted["typed_gaps"].size() == 0 &&
                steps.size() == 2 && steps.at(0)["provider"].text() == name &&
                steps.at(1)["provider"].text() == "write_texts",
            "Unexpected ordinary XPath provider chain");
      if (xpath.find('\0') != xpath.npos)
        check(required_text(emitted, "source").find("\\000") != xpath.npos,
              "Embedded NUL was lost before the XPath callable");
      compile(bundle, dir, emitted);
      const auto program = dir / "program";
      releases.push_back(program);
      auto observations = Json::object();
      for (const auto &probe : entry["probes"].items()) {
        const auto input = required_text(probe, "document");
        check(fixture["documents"].contains(input), "Unknown XML document fixture");
        observations.set(id(probe), run_probe(program, dir / id(probe), probe, fixture["documents"][input], name));
      }
      selected.set(name_in_matrix, object({{"steps", steps}, {"source_sha256", Json::string(file_pin(dir / "component.hpp"))},
                                           {"program_sha256", Json::string(file_pin(program))}, {"observations", observations}}));
    }
    matrix.set(name, selected);
  }
  check(evidence.size() == 4 && file_pin(active) == active_pin, "Unexpected XML trial membership or active change");
  const auto receipt = object({{"schema", Json::string("unllm.xml-reader-preflight/1")},
                               {"fixture_sha256", Json::string(sha256(bytes))}, {"catalog_sha256", Json::string(catalog_pin)},
                               {"active_sha256", Json::string(active_pin)}, {"writer_domain_sha256", Json::string(writer_proof.pin("domain.json"))},
                               {"pinned_evidence", evidence}, {"planner_controls", controls}, {"runtime_matrix", matrix},
                               {"qualified_admissions", Json::number(0)}});
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  for (const auto &program : releases)
    check(fs::remove(program), "Cannot release XML probe program");
  std::cout << "Typed XPath identities and ordinary selector boundaries verified\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
