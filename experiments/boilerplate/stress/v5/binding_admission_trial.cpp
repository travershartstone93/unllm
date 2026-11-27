#include "binding_qualification.h"
#include "harness_sandbox.h"
#include "job_files.h"
#include "package_record.h"
#include "pinned_database.h"
#include "qualified_binding_view.h"
#include "sequence_domain.h"
#include <QByteArray>
#include <iostream>

namespace {
using namespace v5;
using namespace v5::binding_admission;

const fs::path source = UNLLM_SOURCE_DIR;

bool included(const Json &steps, const char *id) {
  for (const auto &step : steps.items())
    if (step["provider"].text() == id) return true;
  return false;
}

Json selected_plan(const fs::path &bundle, const fs::path &bin, const fs::path &work,
                   const Json &selected, bool only_selected,
                   const std::string &format = "text/plain", const std::string &effect = "sort_lines") {
  check(fs::create_directory(work), "Use a fresh plan directory");
  save(work / "selected.json", canonical(selected));
  const auto goal = object({{"outcome", Json::string(effect)}, {"parameters", Json::object()},
                            {"uncovered", Json::array()}});
  // The three-binding trial passes every connector explicitly. The frozen
  // two-binding trial still supplies its writer through the legacy path.
  const auto result = emit_requirements(bundle, bin, work, format, format, goal,
                                        selected, "read_lines", "write_lines", false, !only_selected);
  if (only_selected)
    check(canonical(Json::parse(read_file(work / "contracts.json"))["providers"]) == canonical(selected),
          "Planner received a connector outside the qualified projection");
  const auto plans = result["providers"];
  check(plans.is_array() && plans.size() <= 1, "Unexpected planner result");
  if (plans.size() == 1) return plans.at(0);
  return object({{"status", Json::string("no_chain")},
                 {"plan", object({{"steps", Json::array()}})}, {"typed_gaps", Json::array()},
                 {"gap", Json::string(required_text(result["gaps"], "r"))}});
}

std::string bytes(const Json &probe, const char *field) {
  const auto value = probe[field];
  check(value.is_string() && value.text().size() <= 8192, "Invalid byte fixture");
  const auto hex = QByteArray::fromStdString(value.text());
  const auto data = QByteArray::fromHex(hex);
  check(data.toHex() == hex, "Noncanonical hexadecimal fixture");
  return data.toStdString();
}

void check_missing_file(const fs::path &program, const fs::path &bin, const fs::path &work, bool existing) {
  fs::create_directory(work);
  const auto output = work / "result";
  if (existing) save(output, "sentinel\n");
  const auto command = harness_sandbox({program, work / "missing", output}, source, bin, work, {}, {program});
  const auto result = Process(command).finish(after_ms(10000));
  check(result.exit_code == 1 && (existing ? read_file(output) == "sentinel\n" : !fs::exists(output)),
        "A missing input changed destination state");
  save(work / "verdict.json", canonical(object({{"exit_code", Json::number(result.exit_code)},
                                                 {"initial_destination_present", Json::boolean(existing)},
                                                 {"destination_preserved", Json::boolean(true)}})) + "\n");
}

void check_writer(const fs::path &program, const fs::path &bin, const fs::path &work,
                  const fs::path &input, const std::string &expected, bool directory) {
  fs::create_directory(work);
  const auto output = work / "result";
  if (directory) {
    fs::create_directory(output);
    save(output / "member", "sentinel\n");
  } else {
    save(output, "sentinel\n");
  }
  const auto command = harness_sandbox({program, input, output}, source, bin, work, {}, {program, input});
  const auto result = Process(command).finish(after_ms(10000));
  if (directory)
    check(result.exit_code == 1 && fs::is_directory(output) && read_file(output / "member") == "sentinel\n",
          "Writer failure changed the destination directory");
  else
    check(result.exit_code == 0 && read_file(output) == expected, "Writer failed to replace the existing file");
  save(work / "verdict.json", canonical(object({{"exit_code", Json::number(result.exit_code)},
                                                {"destination_is_directory", Json::boolean(directory)},
                                                {"result_sha256", Json::string(file_pin(directory ? output / "member" : output))}})) + "\n");
}

void reversal_trial(const fs::path &corpus, const fs::path &work, const Json &fixture,
                    const std::string &fixture_pin) {
  const auto parent = open_package(corpus, fixture["catalog"]);
  const auto detached = open_package(corpus, fixture["nested_stage"]);
  const auto parent_pin = required_text(fixture["catalog"], "sha256");
  verify_bundle(parent.root, parent_pin);
  check(parent.manifest["schema"].text() == "unllm.staged-acquisition/1", "Expected a regular catalog");
  const auto active = corpus / "boilerplate/active";
  const auto active_target = fs::read_symlink(active);
  const auto active_pin = file_pin(active / "SHA256SUMS");
  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  const auto flat_row = exact_row(rows, "id", "reverse_order"), nested_row = exact_row(rows, "id", "reverse_groups");
  const auto flat = binding_record(parent, flat_row, exact_row(parent.json("contracts.json"), "provider_id", "x10"));
  const auto nested = qualified_transform(parent, detached, nested_row, parent_pin, active_pin);
  check(flat["key"]["component_id"].text() == "x10" && nested["key"]["component_id"].text() == "x10" &&
            flat["effect"].text() == "reverse_order" && nested["effect"].text() == "reverse_order" &&
            flat["call"].text() == nested["call"].text() && flat["header_sha256"].text() == nested["header_sha256"].text() &&
            flat["logical_id"].text() != nested["logical_id"].text() &&
            flat["contract_sha256"].text() != nested["contract_sha256"].text() &&
            parent.json("evidence/integration.json")["reverse_order"]["staged"]["result"].text() == "passed",
        "Reversal qualifications are not bound to their exact port signatures");
  const auto detached_db = detached.root / "bindings.sqlite";
  const auto index = work / "bindings.sqlite";
  {
    auto db = writable_copy(detached_db, index);
    insert_binding(db.get(), flat);
  }
  const auto projection_pin = file_pin(index);
  const auto bin = fs::canonical("/proc/self/exe").parent_path(), bundle = parent.root / "bundle";
  const auto run_route = [&](sqlite3 *projection, const fs::path &dir, bool grouped) {
    const auto reader = exact_row(rows, "id", grouped ? "read_nested_lists" : "read_lines");
    const auto writer = exact_row(rows, "id", grouped ? "write_nested_lists" : "write_lines");
    auto choices = Json::array();
    choices.push(reader);
    if (lookup(projection, flat["key"], flat)) choices.push(flat_row);
    if (lookup(projection, nested["key"], nested)) choices.push(nested_row);
    choices.push(writer);
    return selected_plan(bundle, bin, dir, choices, true, grouped ? "application/json" : "text/plain", "reverse_order");
  };
  auto programs = Json::object();
  PinnedDatabase both(index, projection_pin);
  for (const bool grouped : {false, true}) {
    const std::string name = grouped ? "nested" : "flat";
    const auto dir = work / name;
    const auto plan = run_route(both.get(), dir, grouped);
    const auto steps = plan["plan"]["steps"];
    check(plan["status"].text() == "complete" && plan["typed_gaps"].size() == 0 && steps.size() == 3 &&
              steps.at(1)["provider"].text() == (grouped ? "reverse_groups" : "reverse_order") &&
              steps.at(1)["from"].text() == (grouped ? "layers" : "strings") &&
              steps.at(1)["to"].text() == (grouped ? "layers" : "strings"), "Wrong same-effect reversal specialization");
    compile(bundle, dir, plan);
    const auto program = dir / "program";
    const auto probes = fixture[name];
    check(probes.is_array() && probes.size() == (grouped ? 4 : 3), "Wrong reversal fixture count");
    auto observations = Json::array();
    for (std::size_t i = 0; i < probes.size(); ++i) {
      const auto check_dir = dir / ("probe-" + std::to_string(i));
      fs::create_directory(check_dir);
      const auto probe = probes.at(i);
      const auto input = grouped ? canonical(probe["input"]) : bytes(probe, "input_hex");
      const auto expected = grouped ? canonical(probe["output"]) : bytes(probe, "output_hex");
      const auto output = execute(program, check_dir, input);
      check((grouped ? canonical(Json::parse(output)) : output) == expected,
            "Reversal output changed: " + required_text(probe, "id"));
      observations.push(object({{"id", probe["id"]}, {"output_sha256", Json::string(sha256(output))}}));
    }
    programs.set(name, object({{"steps", steps}, {"source_sha256", Json::string(file_pin(dir / "component.hpp"))},
                               {"program_sha256", Json::string(file_pin(program))}, {"probes", observations}}));
  }
  auto removals = Json::object();
  for (const bool remove_nested : {false, true}) {
    const auto &removed = remove_nested ? nested : flat;
    const auto &retained = remove_nested ? flat : nested;
    const std::string name = remove_nested ? "nested" : "flat";
    const auto db_path = work / ("without-" + name + ".sqlite");
    {
      auto db = writable_copy(index, db_path);
      delete_binding(db.get(), removed);
    }
    PinnedDatabase reduced(db_path, file_pin(db_path));
    check(!lookup(reduced.get(), removed["key"], removed) && lookup(reduced.get(), retained["key"], retained),
          "Removing one reversal affected its same-effect sibling");
    const auto blocked = run_route(reduced.get(), work / ("without-" + name + "-target"), remove_nested);
    const auto sibling = run_route(reduced.get(), work / ("without-" + name + "-sibling"), !remove_nested);
    check(blocked["status"].text() != "complete" && sibling["status"].text() == "complete" &&
              canonical(sibling["plan"]["steps"]) == canonical(programs[remove_nested ? "flat" : "nested"]["steps"]) &&
              sha256(required_text(sibling, "source")) == programs[remove_nested ? "flat" : "nested"]["source_sha256"].text(),
          "Removal failed to isolate the requested specialization");
    removals.set(name, object({{"blocked_status", blocked["status"]}, {"blocked_gaps", blocked["typed_gaps"]},
                               {"blocked_steps", blocked["plan"]["steps"]},
                               {"sibling_steps", sibling["plan"]["steps"]}, {"sqlite_sha256", Json::string(file_pin(db_path))}}));
  }
  check(fs::read_symlink(active) == active_target && file_pin(active / "SHA256SUMS") == active_pin,
        "Production catalog changed during reversal admission");
  const auto receipt = object({{"schema", Json::string("unllm.private-reversal-admission/1")},
                               {"fixture_sha256", Json::string(fixture_pin)}, {"parent_sha256", Json::string(parent_pin)},
                               {"nested_stage_sha256", fixture["nested_stage"]["sha256"]}, {"active_sha256", Json::string(active_pin)},
                               {"projection_sha256", Json::string(projection_pin)}, {"flat", flat}, {"nested", nested},
                               {"programs", programs}, {"removals", removals}, {"production_activation", Json::boolean(false)}});
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  for (const auto *name : {"flat", "nested"})
    check(fs::remove(work / name / "program"), "Disposable reversal program was not released");
}

void transform_pair_trial(const fs::path &corpus, const fs::path &work,
                          const Json &fixture, const std::string &fixture_pin) {
  const auto parent = open_package(corpus, fixture["catalog"]);
  const auto parent_pin = required_text(fixture["catalog"], "sha256");
  verify_bundle(parent.root, parent_pin);
  check(parent.manifest["schema"].text() == "unllm.staged-acquisition/1", "Expected a regular catalog");
  const auto active = corpus / "boilerplate/active";
  const auto active_target = fs::read_symlink(active);
  const auto active_pin = file_pin(active / "SHA256SUMS");
  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  const auto reader = exact_row(rows, "id", "read_lines"), writer = exact_row(rows, "id", "write_lines");
  const auto transforms = fixture["transforms"];
  check(transforms.is_array() && transforms.size() == 2, "Expected two transform controls");
  const auto first = open_package(corpus, transforms.at(0)["stage"]);
  auto selected = Json::array(), records = Json::array();
  for (const auto &entry : transforms.items()) {
    const auto row = exact_row(rows, "id", required_text(entry, "binding"));
    check(sequence_candidate(row) && row["when"].null(), "Expected an unconditional sequence transform");
    const auto stage = open_package(corpus, entry["stage"]);
    records.push(qualified_transform(parent, stage, row, parent_pin, active_pin));
    selected.push(row);
  }
  check(records.at(0)["effect"].text() != records.at(1)["effect"].text(), "Expected distinct transform effects");
  const auto index = work / "bindings.sqlite";
  {
    auto db = writable_copy(first.root / "bindings.sqlite", index);
    insert_binding(db.get(), records.at(1));
  }
  const auto bundle = parent.root / "bundle", bin = fs::canonical("/proc/self/exe").parent_path();
  const auto projection_pin = file_pin(index);
  PinnedDatabase both(index, projection_pin);
  auto plan = [&](sqlite3 *db, const fs::path &dir, std::size_t requested) {
    auto choices = Json::array();
    choices.push(reader);
    for (std::size_t i = 0; i < records.size(); ++i) {
      const auto record = records.at(i);
      if (lookup(db, record["key"], record)) choices.push(selected.at(i));
    }
    choices.push(writer);
    return selected_plan(bundle, bin, dir, choices, true, "text/plain", required_text(records.at(requested), "effect"));
  };
  auto programs = Json::array();
  std::vector<fs::path> releases;
  for (std::size_t i = 0; i < records.size(); ++i) {
    const auto dir = work / ("full-" + std::to_string(i));
    const auto emitted = plan(both.get(), dir, i), steps = emitted["plan"]["steps"];
    const auto entry = transforms.at(i);
    check(emitted["status"].text() == "complete" && emitted["typed_gaps"].size() == 0 && steps.size() == 3 &&
              steps.at(0)["provider"].text() == "read_lines" && steps.at(1)["provider"].text() == entry["binding"].text() &&
              steps.at(1)["from"].text() == "strings" && steps.at(1)["to"].text() == "strings" &&
              steps.at(2)["provider"].text() == "write_lines", "Ordinary planner used the wrong transform chain");
    compile(bundle, dir, emitted);
    const auto program = dir / "program";
    releases.push_back(program);
    const auto examples = entry["examples"];
    check(examples.is_array() && examples.size() != 0 && examples.size() <= 16, "Invalid transform fixture count");
    auto observations = Json::array();
    for (std::size_t j = 0; j < examples.size(); ++j) {
      const auto probe = examples.at(j);
      const auto input = encode(probe["input"]), expected = encode(probe["output"]);
      const auto path = dir / ("probe-" + std::to_string(j));
      check(fs::create_directory(path), "Existing transform probe directory");
      const auto output = execute(program, path, input);
      check(output == expected, "Unexpected transform bytes at " + path.filename().string());
      observations.push(object({{"input_sha256", Json::string(sha256(input))}, {"output_sha256", Json::string(sha256(output))}}));
    }
    programs.push(object({{"binding", records.at(i)}, {"stage_sha256", entry["stage"]["sha256"]}, {"steps", steps},
                          {"source_sha256", Json::string(file_pin(dir / "component.hpp"))},
                          {"program_sha256", Json::string(file_pin(program))}, {"probes", observations}}));
  }
  auto removals = Json::array();
  for (std::size_t i = 0; i < records.size(); ++i) {
    const auto suffix = std::to_string(i);
    const auto reduced_path = work / ("without-" + suffix + ".sqlite");
    {
      auto db = writable_copy(index, reduced_path);
      delete_binding(db.get(), records.at(i));
    }
    const auto reduced_pin = file_pin(reduced_path);
    PinnedDatabase reduced(reduced_path, reduced_pin);
    const auto sibling = 1 - i;
    const auto absent = records.at(i), present = records.at(sibling);
    check(!lookup(reduced.get(), absent["key"], absent) && lookup(reduced.get(), present["key"], present),
          "Exact transform removal affected a sibling");
    const auto blocked = plan(reduced.get(), work / ("without-target-" + suffix), i);
    const auto kept = plan(reduced.get(), work / ("without-sibling-" + suffix), sibling);
    check(blocked["status"].text() == "no_chain" &&
              blocked["gap"].text().find("No provider chain for requested outcomes:") == 0 &&
              kept["status"].text() == "complete" && canonical(kept["plan"]["steps"]) == canonical(programs.at(sibling)["steps"]) &&
              sha256(required_text(kept, "source")) == programs.at(sibling)["source_sha256"].text(),
          "Transform ablation did not isolate the unresolved outcome");
    removals.push(object({{"removed", absent["key"]}, {"surviving", present["key"]}, {"target_status", blocked["status"]},
                          {"diagnostic", blocked["gap"]}, {"surviving_source_sha256", programs.at(sibling)["source_sha256"]},
                          {"sqlite_sha256", Json::string(reduced_pin)}}));
  }
  check(fs::read_symlink(active) == active_target && file_pin(active / "SHA256SUMS") == active_pin,
        "Production catalog changed during transform admission");
  const auto receipt = object({{"schema", Json::string("unllm.private-transform-admission/1")},
                               {"fixture_sha256", Json::string(fixture_pin)}, {"parent_sha256", Json::string(parent_pin)},
                               {"active_sha256", Json::string(active_pin)}, {"projection_sha256", Json::string(projection_pin)},
                               {"programs", programs}, {"removals", removals}, {"production_activation", Json::boolean(false)}});
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  for (const auto &program : releases)
    check(fs::remove(program), "Disposable transform program was not released");
}

void qualified_batch_trial(const fs::path &corpus, const fs::path &work,
                           const Json &fixture, const std::string &fixture_pin) {
  const auto catalog = open_package(corpus, fixture["catalog"]);
  const auto catalog_pin = required_text(fixture["catalog"], "sha256");
  const auto proof_parent = required_text(fixture, "qualification_parent_sha256");
  const auto active = corpus / "boilerplate/active";
  const auto active_pin = file_pin(active / "SHA256SUMS");
  const auto active_target = fs::read_symlink(active);
  verify_bundle(catalog.root, catalog_pin);
  check(catalog.manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            catalog.manifest["baseline_sha256"].text() == active_pin, "Wrong batch catalog");
  const auto bundle = catalog.root / "bundle", bin = fs::canonical("/proc/self/exe").parent_path();
  const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
  const auto mode = required_text(fixture, "qualification_source");
  check(mode == "catalog" || mode == "detached", "Unknown batch qualification source");
  const QualifiedBindingView view(catalog);
  const PinnedDatabase db(catalog.root / "contracts.sqlite", catalog.pin("contracts.sqlite"));
  auto choices = Json::array(), evidence = Json::object();
  for (const auto &ref : fixture["qualifications"].items()) {
    const auto id = required_text(ref, "binding");
    check(!evidence.contains(id), "Duplicate batch qualification");
    const auto row = exact_row(rows, "id", id);
    const auto expected = qualified_transform(catalog, open_package(corpus, ref), row, proof_parent, active_pin);
    const auto hit = view.select(db.get(), rows, id, required_text(row, "from"), required_text(row, "to"),
                                 {"postconditions", "invariants"});
    if (mode == "catalog")
      check(!hit.null() && canonical(hit["record"]) == canonical(expected) && hit["manifest_sha256"].text() == ref["sha256"].text(),
            "Catalog differs from independent qualification: " + id);
    else
      check(hit.null(), "Baseline already admits " + id);
    choices.push(mode == "catalog" ? hit["raw"] : row);
    evidence.set(id, expected);
  }
  check(choices.size() > 0 && choices.size() <= 16, "Invalid qualification batch size");
  auto programs = Json::object(), removals = Json::object();
  std::vector<fs::path> releases;
  for (const auto &route : fixture["routes"].items()) {
    const auto name = required_text(route, "id");
    check(!programs.contains(name) && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == name.npos,
          "Invalid or duplicate route ID");
    const auto writer = exact_row(rows, "id", required_text(route, "writer"));
    const auto expected = route["bindings"];
    auto sequence = Json::array();
    for (const auto &id : expected.items()) {
      const auto record = evidence[id.text()];
      check(!record.null(), "Route requires an unqualified outcome");
      sequence.push(object({{"outcome", record["effect"]}, {"parameters", Json::object()}}));
    }
    check(sequence.size() >= 1 && sequence.size() <= 8, "Invalid batch route length");
    const auto goal = object({{"operations", sequence}, {"uncovered", Json::array()}});
    const auto plan = [&](const fs::path &dir, const std::string &excluded = {}) {
      check(fs::create_directories(dir), "Use a fresh batch plan directory");
      auto pool = Json::array();
      for (const auto &row : choices.items())
        if (row["id"].text() != excluded) pool.push(row);
      pool.push(writer);
      return emit_requirements(bundle, bin, dir, "application/json", "application/json",
                               goal, pool, {}, {}, false, false);
    };
    const auto dir = work / name;
    const auto full = plan(dir);
    check(full["providers"].size() == 1, "Batch goal produced no unique plan: " + name);
    const auto emitted = full["providers"].at(0), steps = emitted["plan"]["steps"];
    check(emitted["status"].text() == "complete" && emitted["typed_gaps"].size() == 0 &&
              steps.size() == expected.size() + 1 &&
              steps.at(expected.size())["provider"].text() == writer["id"].text(),
          "Batch goal did not produce a complete route: " + name);
    for (std::size_t i = 0; i < expected.size(); ++i) {
      const auto id = expected.at(i).text();
      const auto key = evidence[id]["key"], step = steps.at(i);
      const auto tagged = expected.size() == 1 ? id : "op_" + std::to_string(i) + "_" + id;
      check(step["provider"].text() == tagged && step["from"].text() == key["from"].text() &&
                step["to"].text() == key["to"].text(), "Batch planner chose the wrong specialization: " + name);
    }
    compile(bundle, dir, emitted);
    const auto program = dir / "program";
    releases.push_back(program);
    auto verdicts = Json::array();
    const auto probes = route["cases"];
    check(probes.is_array() && probes.size() > 0 && probes.size() <= 16, "Invalid batch case count");
    for (std::size_t i = 0; i < probes.size(); ++i) {
      const auto probe = probes.at(i);
      const auto check_dir = dir / ("probe-" + std::to_string(i));
      fs::create_directories(check_dir / "out");
      save(check_dir / "input", canonical(probe["input"]));
      const bool refusal = probe["refusal"].flag();
      const auto dest = check_dir / "out/result";
      if (refusal) save(dest, "sentinel\n");
      auto args = harness_sandbox_base();
      args.insert(args.end(), {"--ro-bind", program, "/program", "--ro-bind", check_dir / "input", "/input",
                                "--bind", check_dir / "out", "/out", "--", "/program", "/input", "/out/result"});
      const auto actual = Process(args).finish(after_ms(10000));
      const auto output = read_file(dest, 65536);
      check(actual.exit_code == (refusal ? 1 : 0) &&
                (refusal ? output == "sentinel\n" : canonical(Json::parse(output)) == canonical(probe["output"])),
            "Batch behavior differs: " + name + "/" + required_text(probe, "id"));
      verdicts.push(object({{"id", probe["id"]}, {"exit_code", Json::number(actual.exit_code)},
                            {"output_sha256", Json::string(sha256(output))}}));
    }
    auto ablations = Json::object();
    for (const auto &entry : expected.items()) {
      const auto id = entry.text();
      const auto removed = plan(dir / ("without-" + id), id);
      const auto routes = removed["providers"];
      check(routes.size() == 0 ||
                (routes.size() == 1 && routes.at(0)["status"].text() != "complete"),
            "Required batch binding was replaceable: " + name + "/" + id);
      ablations.set(id, object({{"gaps", removed["gaps"]}, {"partial_routes", routes}}));
    }
    removals.set(name, ablations);
    programs.set(name, object({{"steps", steps}, {"verdicts", verdicts},
                               {"source_sha256", Json::string(file_pin(dir / "component.hpp"))},
                               {"program_sha256", Json::string(file_pin(program))}}));
  }
  check(programs.size() > 0 && fs::read_symlink(active) == active_target &&
            file_pin(active / "SHA256SUMS") == active_pin, "Missing batch routes or changed production");
  const auto result = object({{"schema", Json::string("unllm.qualified-batch-replay/1")},
                              {"fixture_sha256", Json::string(fixture_pin)}, {"catalog_sha256", Json::string(catalog_pin)},
                              {"active_sha256", Json::string(active_pin)}, {"qualification_source", Json::string(mode)},
                              {"evidence", evidence}, {"programs", programs}, {"removals", removals}});
  save(work / "receipt.json", canonical(result) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  for (const auto &program : releases)
    check(fs::remove(program), "Disposable batch program was not released");
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4 || argc == 5, "Usage: v5-binding-admission-trial CORPUS_MOUNT FIXTURE NEW_DIRECTORY [WRITER_FIXTURE]");
  const bool qualified_writer = argc == 5;
  const auto corpus = fs::canonical(argv[1]) / "unllm";
  const auto work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh trial directory on the corpus volume");
  const auto fixture_bytes = read_file(argv[2], 65536);
  const auto fixture = Json::parse(fixture_bytes);
  if (fixture["schema"].text() == "unllm.qualified-batch-cases/1") {
    check(!qualified_writer, "The batch fixture pins its writer choices");
    qualified_batch_trial(corpus, work, fixture, sha256(fixture_bytes));
    std::cout << "Qualified batch and complete ordinary planner routes verified\n";
    return 0;
  }
  if (fixture["schema"].text() == "unllm.binding-reversal-cases/1") {
    check(!qualified_writer, "The reversal trial has its own connectors");
    reversal_trial(corpus, work, fixture, sha256(fixture_bytes));
    std::cout << "Two same-effect x10 bindings routed to distinct ports\n";
    return 0;
  }
  if (fixture["schema"].text() == "unllm.binding-transform-cases/1") {
    check(!qualified_writer, "The transform pair uses pinned parent connectors");
    transform_pair_trial(corpus, work, fixture, sha256(fixture_bytes));
    std::cout << "Two detached transforms verified through the ordinary planner\n";
    return 0;
  }
  check(fixture["schema"].text() == "unllm.binding-admission-cases/1", "Wrong admission fixture");
  const auto parent = open_package(corpus, fixture["catalog"]);
  const auto detached = open_package(corpus, fixture["reader_stage"]);
  const auto parent_pin = required_text(fixture["catalog"], "sha256");
  const auto bundle = parent.root / "bundle";
  verify_bundle(parent.root, parent_pin);
  check(parent.manifest["schema"].text() == "unllm.staged-acquisition/1", "Expected a regular catalog");
  const auto active = corpus / "boilerplate/active";
  const auto active_target = fs::read_symlink(active);
  const auto active_pin = file_pin(active / "SHA256SUMS");
  verify_qualification(detached, parent_pin, active_pin);
  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  const auto read_row = exact_row(rows, "id", "read_lines"), sort_row = exact_row(rows, "id", "sort_lines");
  const auto sorter = binding_record(parent, sort_row, exact_row(parent.json("contracts.json"), "provider_id", "x09"));
  const auto reader = binding_record(parent, read_row, detached.json("contract.json"));
  const auto payload = detached.json("payload.json");
  const auto reader_id = reader["logical_id"].text();
  check(reader["effect"].null() && sorter["effect"].text() == "sort_lines" &&
            reader_id != sorter["logical_id"].text() &&
            reader["contract_sha256"].text() != sorter["contract_sha256"].text() &&
            reader["header_sha256"].text() == sorter["header_sha256"].text() &&
            reader["header_sha256"].text() == detached.pin("original/headers/text_ops.hpp") &&
            reader["contract_sha256"].text() == detached.pin("contract.json") &&
            detached.manifest["binding_id"].text() == reader_id &&
            payload["schema"].text() == "unllm.staged-binding-qualifications/1" &&
            payload["catalog_sha256"].text() == parent_pin &&
            payload["qualified_logical_id"].text() == reader_id &&
            payload["contract_file"].text() == "contract.json" &&
            payload["bindings"].size() == 1 && canonical(payload["bindings"].at(0)) == canonical(reader),
        "Detached reader qualification does not match the parent row");
  check(detached.json("tested-programs.json")["verdict"].text() == "passed" &&
            detached.json("standalone.json")["cases"].size() == 13 &&
            detached.json("integration.json")["staged"]["cases"].size() == 26 &&
            parent.json("evidence/integration.json")["sort_lines"]["staged"]["result"].text() == "passed",
        "Missing qualified read or sort evidence");
  const auto reader_db = detached.root / "bindings.sqlite";
  PinnedDatabase detached_projection(reader_db, detached.pin("bindings.sqlite"));
  check(lookup(detached_projection.get(), reader["key"], reader), "Detached reader is absent from its projection");

  Json writer, raw_writer, writer_ref;
  std::string writer_fixture_pin;
  if (qualified_writer) {
    const auto bytes = read_file(argv[4], 65536);
    writer_fixture_pin = sha256(bytes);
    const auto spec = Json::parse(bytes);
    check(spec["schema"].text() == "unllm.binding-writer-cases/1", "Wrong writer fixture");
    writer_ref = spec["writer_stage"];
    const auto stage = open_package(corpus, writer_ref);
    verify_qualification(stage, parent_pin, active_pin);
    raw_writer = exact_row(rows, "id", "write_lines");
    writer = binding_record(parent, raw_writer, stage.json("contract.json"));
    const auto payload = stage.json("payload.json");
    check(writer["effect"].null() && writer["header_sha256"].text() == sorter["header_sha256"].text() &&
              writer["header_sha256"].text() == stage.pin("original/headers/text_ops.hpp") &&
              writer["contract_sha256"].text() == stage.pin("contract.json") &&
              writer["logical_id"].text() == stage.manifest["binding_id"].text() &&
              payload["schema"].text() == "unllm.staged-binding-qualifications/1" &&
              payload["qualified_logical_id"].text() == writer["logical_id"].text() &&
              payload["catalog_sha256"].text() == parent_pin && payload["contract_file"].text() == "contract.json" &&
              payload["bindings"].size() == 2 &&
              canonical(exact_row(payload["bindings"], "logical_id", writer["logical_id"].text())) == canonical(writer) &&
              canonical(exact_row(payload["bindings"], "logical_id", sorter["logical_id"].text())) == canonical(sorter) &&
              stage.json("tested-programs.json")["verdict"].text() == "passed" &&
              stage.json("standalone.json")["cases"].size() == 9 &&
              stage.json("integration.json")["staged"]["cases"].size() == 8,
          "Writer qualification does not match its parent row and sorter sibling");
    PinnedDatabase proof(stage.root / "bindings.sqlite", stage.pin("bindings.sqlite"));
    check(lookup(proof.get(), writer["key"], writer) && lookup(proof.get(), sorter["key"], sorter),
          "Detached writer identity is absent from its projection");
  }
  const std::vector<std::pair<Json, Json>> bindings{{reader, read_row}, {sorter, sort_row}, {writer, raw_writer}};

  const auto v1 = parent.root / "contracts.sqlite";
  check(file_pin(v1) == parent.pin("contracts.sqlite"), "Parent projection differs from its manifest");
  {
    auto old = writable_copy(v1, work / "v1-constraint.sqlite");
    auto duplicate = prepare(old.get(), "INSERT INTO provider SELECT 'read_lines', provider, ?, family, level FROM provider WHERE provider='x09'");
    bind_text(duplicate, 1, reader["contract_sha256"].text());
    check(sqlite3_step(duplicate.get()) == SQLITE_CONSTRAINT, "V1 unexpectedly permits two qualifications for component x09");
  }
  const auto index = work / "bindings.sqlite";
  {
    auto db = writable_copy(reader_db, index);
    insert_binding(db.get(), sorter);
    if (qualified_writer) insert_binding(db.get(), writer);
  }
  const auto projection_pin = file_pin(index);
  PinnedDatabase both(index, projection_pin);
  check(lookup(both.get(), reader["key"], reader) && lookup(both.get(), sorter["key"], sorter),
        "Private projection lost either qualification");
  auto wrong_port = reader["key"].clone();
  wrong_port.set("from", sorter["key"]["from"]);
  check(!lookup(both.get(), wrong_port, reader), "Reader lookup accepted the sorter's input port");
  const auto swapped_db = work / "swapped-contract.sqlite";
  {
    auto swapped = writable_copy(index, swapped_db);
    auto overwrite = prepare(swapped.get(), "UPDATE binding SET contract_sha256=? WHERE logical_id=?");
    bind_text(overwrite, 1, sorter["contract_sha256"].text());
    bind_text(overwrite, 2, reader_id);
    check(sqlite3_step(overwrite.get()) == SQLITE_DONE && sqlite3_changes(swapped.get()) == 1,
          "Could not stage private contract substitution");
  }
  const auto swapped_pin = file_pin(swapped_db);
  check(swapped_pin != projection_pin, "Substitution control did not change the projection");
  PinnedDatabase swapped(swapped_db, swapped_pin);
  bool refused_swap = false;
  try {
    (void)lookup(swapped.get(), reader["key"], reader);
  } catch (const std::exception &error) {
    check(std::string_view(error.what()) == "Projected binding identity mismatch", "Unexpected lookup error");
    refused_swap = true;
  }
  check(refused_swap, "Reader accepted the sorter's contract digest");

  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto from_projection = [&](sqlite3 *db, const fs::path &dir) {
    auto selected = Json::array();
    for (const auto &[record, raw] : bindings)
      if (!record.null() && lookup(db, record["key"], record)) selected.push(raw);
    return selected_plan(bundle, bin, dir, selected, qualified_writer);
  };
  const auto program_dir = work / "combined";
  const auto plan = from_projection(both.get(), program_dir);
  const auto steps = plan["plan"]["steps"];
  auto chain = Json::array();
  for (const auto &step : steps.items()) chain.push(step["provider"]);
  check(plan["status"].text() == "complete" &&
            canonical(chain) == R"(["read_lines","sort_lines","write_lines"])" &&
            plan["typed_gaps"].size() == 0, "Ordinary planner did not use the exact binding chain");

  auto ablation = [&](const Json &removed) {
    const auto name = required_text(removed["key"], "binding_id");
    const auto db_path = work / ("without-" + name + ".sqlite");
    {
      auto db = writable_copy(index, db_path);
      delete_binding(db.get(), removed);
    }
    PinnedDatabase projection(db_path, file_pin(db_path));
    for (const auto &[record, raw] : bindings)
      if (!record.null())
        check(lookup(projection.get(), record["key"], record) ==
                  (record["logical_id"].text() != removed["logical_id"].text()),
              "Exact binding removal affected a sibling");
    const auto branch = work / ("without-" + name);
    const auto result = from_projection(projection.get(), branch);
    const auto used = result["plan"]["steps"];
    check(result["status"].text() != "complete" && !included(used, name.c_str()) &&
              !fs::exists(branch / "program"), "Omitted binding still produced a complete plan");
    return object({{"status", result["status"]}, {"steps", used}, {"gaps", result["typed_gaps"]},
                   {"diagnostic", result["gap"]}});
  };
  const auto no_reader = ablation(reader), no_sorter = ablation(sorter);
  check(included(no_reader["steps"], "sort_lines") && no_reader["gaps"].size() == 1 &&
            no_reader["gaps"].at(0)["from"].text() == "in:text/plain" &&
            no_reader["gaps"].at(0)["to"].text() == "strings",
        "With the reader removed the plan should retain the sorter and its input gap");
  check(no_sorter["status"].text() == "no_chain" &&
            no_sorter["diagnostic"].text().find("No provider chain for requested outcomes:") == 0 &&
            no_sorter["diagnostic"].text().find("\"outcome\":\"sort_lines\"") != std::string::npos,
        "With the sorter removed the requested outcome should be unresolved");
  Json no_writer;
  if (qualified_writer) {
    no_writer = ablation(writer);
    check(included(no_writer["steps"], "read_lines") && included(no_writer["steps"], "sort_lines") &&
              no_writer["gaps"].size() == 1 && no_writer["gaps"].at(0)["from"].text() == "strings" &&
              no_writer["gaps"].at(0)["to"].text() == "out:text/plain",
          "With the writer removed the reader and sorter should reach a typed sink gap");
  }

  compile(bundle, program_dir, plan);
  auto observations = Json::array();
  const auto program = program_dir / "program";
  const auto probes = fixture["cases"];
  check(probes.is_array() && probes.size() == 5, "Wrong byte fixture count");
  for (std::size_t i = 0; i < probes.size(); ++i) {
    const auto probe = probes.at(i);
    const auto input = bytes(probe, "input_hex"), expected = bytes(probe, "output_hex");
    const auto dir = work / ("probe-" + std::to_string(i));
    fs::create_directory(dir);
    const auto output = execute(program, dir, input);
    check(output == expected, "Byte fixture failed: " + probe["id"].text());
    observations.push(object({{"case", probe["id"]}, {"input_sha256", Json::string(sha256(input))},
                              {"output_sha256", Json::string(sha256(output))}}));
    if (qualified_writer)
      check_writer(program, bin, work / ("replace-" + std::to_string(i)), dir / "input", expected, false);
  }
  if (qualified_writer) check_writer(program, bin, work / "output-directory", work / "probe-1/input", "", true);
  check_missing_file(program, bin, work / "missing-new", false);
  check_missing_file(program, bin, work / "missing-existing", true);
  check(fs::read_symlink(active) == active_target && file_pin(active / "SHA256SUMS") == active_pin,
        "Production catalog changed during the private trial");
  auto receipt = object({{"schema", Json::string("unllm.private-binding-admission/1")},
                         {"fixture_sha256", Json::string(sha256(fixture_bytes))},
                         {"parent_sha256", Json::string(parent_pin)},
                         {"reader_stage_sha256", fixture["reader_stage"]["sha256"]},
                         {"active_sha256", Json::string(active_pin)},
                         {"projection_sha256", Json::string(projection_pin)},
                         {"reader", reader}, {"sorter", sorter}, {"chain", chain},
                         {"without_reader", no_reader}, {"without_sorter", no_sorter},
                         {"legacy_v1_component_collision", Json::boolean(true)},
                         {"wrong_input_port_refused", Json::boolean(true)},
                         {"wrong_contract_refused", Json::boolean(true)},
                         {"swapped_projection_sha256", Json::string(swapped_pin)},
                         {"source_sha256", Json::string(file_pin(program_dir / "component.hpp"))},
                         {"program_sha256", Json::string(file_pin(program))},
                         {"probes", observations}, {"missing_file_states_preserved", Json::number(2)},
                         {"production_activation", Json::boolean(false)}});
  if (qualified_writer) {
    receipt.set("writer", writer);
    receipt.set("writer_stage_sha256", writer_ref["sha256"]);
    receipt.set("writer_fixture_sha256", Json::string(writer_fixture_pin));
    receipt.set("without_writer", no_writer);
    receipt.set("legacy_connectors_used", Json::boolean(false));
    receipt.set("existing_files_replaced", Json::number(probes.size()));
    receipt.set("output_directory_preserved_on_failure", Json::boolean(true));
  }
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  check(fs::remove(program), "Disposable trial program was not released");
  if (qualified_writer)
    std::cout << "Three exact x09 bindings selected; thirteen byte and file-state checks passed\n";
  else
    std::cout << "Two exact x09 bindings selected; five byte checks and two file-state checks passed\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
