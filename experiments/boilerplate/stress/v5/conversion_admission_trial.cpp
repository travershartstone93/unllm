#include "binding_qualification.h"
#include "harness_sandbox.h"
#include "job_files.h"
#include <iostream>
#include <set>

namespace {
using namespace v5;
using namespace v5::binding_admission;

void replay(const fs::path &program, const fs::path &work, const fs::path &archive,
            const Json &verdicts) {
  check(verdicts.is_array() && verdicts.size() == 18, "Wrong frozen verification population");
  std::set<std::string> seen;
  for (const auto &expected : verdicts.items()) {
    const auto family = required_text(expected, "family");
    const auto dest = required_text(expected, "destination");
    const auto index = expected["case"];
    check((family == "public" || family == "held") && (dest == "absent" || dest == "existing") &&
              index.is_integer() && index.integer() >= 0 && index.integer() < (family == "public" ? 3 : 6),
          "Invalid frozen file case");
    const auto label = family + "-" + std::to_string(index.integer()) + "-" + dest;
    check(seen.insert(label).second, "Repeated frozen file case");
    const auto dir = work / label;
    fs::create_directories(dir / "tmp");
    fs::create_directory(dir / "out");
    const auto output = dir / "out/result.json";
    if (dest == "existing") save(output, "sentinel\n");
    auto command = harness_sandbox_base();
    command.insert(command.end(), {"--ro-bind", program, "/program", "--bind", dir / "tmp", "/tmp",
                                   "--bind", dir / "out", "/out"});
    const auto digest = expected["input_sha256"];
    if (!digest.null()) {
      const auto input = archive / (family == "public" ? "public-input" : "held/input") /
                         std::to_string(index.integer()) / "input.gz";
      check(file_pin(input) == digest.text(), "Frozen compressed input changed");
      command.insert(command.end(), {"--ro-bind", input, "/input.gz"});
    }
    command.insert(command.end(), {"--chdir", "/out", "--", "/program", "/input.gz", "/out/result.json"});
    const auto result = Process(command).finish(after_ms(10000));
    save(dir / "stdout", result.out);
    save(dir / "stderr", result.err);
    check(result.exit_code == expected["exit_code"].integer() && fs::is_empty(dir / "tmp"),
          "Qualified decoder changed the exit or cleanup verdict: " + label);
    if (result.exit_code == 0) {
      check(file_pin(output) == expected["output_sha256"].text(), "Qualified output changed: " + label);
    } else {
      check(result.exit_code == 1 && expected["destination_preserved"].flag() &&
                (dest == "existing" ? read_file(output) == "sentinel\n" : !fs::exists(output)),
            "Qualified failure changed the destination: " + label);
    }
    const auto count = std::distance(fs::directory_iterator(dir / "out"), fs::directory_iterator{});
    check(count == (result.exit_code == 0 || dest == "existing" ? 1 : 0), "Unexpected output artifact: " + label);
  }
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-conversion-admission-trial CORPUS_MOUNT FIXTURE NEW_DIRECTORY");
  const auto corpus = fs::canonical(argv[1]) / "unllm";
  const auto work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh trial directory on the corpus volume");
  const auto bytes = read_file(argv[2], 65536);
  const auto spec = Json::parse(bytes);
  check(spec["schema"].text() == "unllm.conversion-admission-cases/1", "Wrong conversion fixture schema");
  const auto parent = open_package(corpus, spec["catalog"]);
  const auto parent_pin = required_text(spec["catalog"], "sha256");
  verify_bundle(parent.root, parent_pin);
  const auto active = corpus / "boilerplate/active";
  const auto active_target = fs::read_symlink(active);
  const auto active_pin = file_pin(active / "SHA256SUMS");

  const auto ref = spec["baseline"];
  const auto archive = fs::canonical(corpus / required_text(ref, "path"));
  check(archive.parent_path() == corpus / "experiments" &&
            file_pin(archive / "SHA256SUMS") == required_text(ref, "sha256"), "Wrong baseline archive");
  run({"sha256sum", "--strict", "--quiet", "--check", "SHA256SUMS"}, archive);
  const auto previous = pinned_json(archive / "comparison.json", required_text(ref, "comparison_sha256"));
  check(previous["schema"].text() == "unllm.gzip-trim-baseline/1" && previous["active_sha256"].text() == active_pin,
        "Baseline and conversion use different active generations");
  const auto verdicts = previous["verdicts"];
  const auto baseline_steps = pinned_json(archive / "raw/emission.json", required_text(ref, "emission_sha256"))
                                  ["providers"].at(0)["plan"]["steps"];
  const auto request = pinned_json(archive / "raw/response.json", required_text(ref, "goal_sha256"));
  const auto goal = request["roles"].at(0)["requirement"];

  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  const auto decoder = exact_row(rows, "id", "decoded_text");
  const auto reader = exact_row(rows, "id", "read_lines");
  const auto stage = open_package(corpus, spec["decoder_stage"]);
  const auto read_stage = open_package(corpus, spec["reader_stage"]);
  const auto conversion = qualified_binding(parent, stage, decoder, parent_pin, active_pin);
  const auto plain = qualified_binding(parent, read_stage, reader, parent_pin, active_pin);
  check(conversion["key"]["from"].text() == "decoded_bytes" && plain["key"]["from"].text() == "in:text/plain" &&
            conversion["key"]["to"].text() == "strings" && plain["key"]["to"].text() == "strings" &&
            conversion["key"]["component_id"].text() == plain["key"]["component_id"].text() &&
            conversion["header_sha256"].text() == plain["header_sha256"].text() &&
            conversion["effect"].null() && plain["effect"].null(), "Wrong conversion and reader comparison");
  bool wrong_stage_refused = false;
  try {
    (void)qualified_binding(parent, read_stage, decoder, parent_pin, active_pin);
  } catch (const std::exception &error) {
    check(std::string_view(error.what()) == "Contract does not bind the exact admitted callable: decoded_text",
          "Wrong refusal for same-header reader substitution");
    wrong_stage_refused = true;
  }
  check(wrong_stage_refused, "The plain reader stage was accepted as a decoder");

  const auto qualified = work / "qualified.sqlite", removed = work / "removed.sqlite";
  {
    auto db = writable_copy(stage.root / "bindings.sqlite", qualified);
    insert_binding(db.get(), plain);
  }
  {
    auto db = writable_copy(qualified, removed);
    delete_binding(db.get(), conversion);
  }
  const auto bundle = parent.root / "bundle", bin = fs::canonical("/proc/self/exe").parent_path();
  auto plan = [&](const fs::path &db_path, const fs::path &dir, bool include) {
    const PinnedDatabase db(db_path, file_pin(db_path));
    const bool present = lookup(db.get(), conversion["key"], conversion);
    check(present == include && lookup(db.get(), plain["key"], plain), "Conversion removal affected the plain reader");
    auto selected = Json::array();
    for (const auto *id : {"gzip_intermediate", "trim_lines", "write_texts"})
      selected.push(exact_row(rows, "id", id));
    selected.push(reader);
    if (present) selected.push(decoder);
    fs::create_directory(dir);
    const auto result = emit_requirements(bundle, bin, dir, "application/gzip", "application/json", goal,
                                          selected, {}, {}, false, false);
    const auto providers = result["providers"];
    check(providers.is_array() && providers.size() == 1, "Unexpected conversion plan population");
    return providers.at(0);
  };
  const auto build = work / "qualified";
  const auto emitted = plan(qualified, build, true);
  const auto source_pin = required_text(previous, "source_sha256"), program_pin = required_text(previous, "program_sha256");
  check(emitted["status"].text() == "complete" && canonical(emitted["plan"]["steps"]) == canonical(baseline_steps) &&
            sha256(required_text(emitted, "source")) == source_pin, "Qualified conversion changed the frozen emission");
  const auto cut = plan(removed, work / "removed", false);
  const auto gap = cut["typed_gaps"];
  check(cut["status"].text() == "partial" && gap.size() == 1 && gap.at(0)["from"].text() == "decoded_bytes" &&
            gap.at(0)["to"].text() == "strings" && canonical(gap) == canonical(previous["without_decoder"]["gaps"]),
        "Removing decoded_text did not restore the frozen typed gap");

  Args packages;
  for (const auto &module : Json::parse(read_file(archive / "raw/link-packages.json")).items()) {
    check(module.is_string(), "Wrong baseline link package");
    packages.push_back(module.text());
  }
  compile(bundle, build, emitted, read_file(archive / "raw/main.cpp"), packages);
  const auto program = build / "program";
  check(file_pin(program) == program_pin, "Qualified conversion changed the frozen executable");
  replay(program, work / "replay", archive, verdicts);
  check(fs::read_symlink(active) == active_target && file_pin(active / "SHA256SUMS") == active_pin,
        "Active generation changed during the conversion trial");
  auto receipt = object({{"schema", Json::string("unllm.conversion-admission-trial/1")},
                         {"fixture_sha256", Json::string(sha256(bytes))}, {"parent_sha256", Json::string(parent_pin)},
                         {"active_sha256", Json::string(active_pin)}, {"baseline_sha256", ref["comparison_sha256"]},
                         {"decoder_stage_sha256", spec["decoder_stage"]["sha256"]},
                         {"reader_stage_sha256", spec["reader_stage"]["sha256"]}, {"conversion", conversion}, {"plain_reader", plain},
                         {"source_sha256", Json::string(source_pin)}, {"program_sha256", Json::string(program_pin)},
                         {"steps", baseline_steps}, {"removed_gaps", gap}, {"verified_cases", verdicts},
                         {"same_header_substitution_refused", Json::boolean(wrong_stage_refused)},
                         {"plain_reader_retained", Json::boolean(true)}, {"production_activation", Json::boolean(false)}});
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  check(fs::remove(program), "Disposable conversion program was not released");
  std::cout << "Exact typed conversion reproduced 18 frozen file verdicts\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
