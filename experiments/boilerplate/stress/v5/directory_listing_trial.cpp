#include "harness_sandbox.h"
#include "job_files.h"
#include "qualified_binding_view.h"
#include <iostream>
#include <set>
#include <sys/stat.h>

namespace {
using namespace v5;
using namespace v5::binding_admission;

fs::path entry_path(const fs::path &root, const std::string &name) {
  const fs::path path(name);
  check(!name.empty() && !path.is_absolute() && name.find('\0') == name.npos,
        "Invalid directory fixture path");
  for (const auto &part : path)
    check(!part.empty() && part != "." && part != "..", "Invalid directory fixture component");
  const auto full = root / path;
  check(fs::weakly_canonical(full) == full, "Directory fixture entry crosses a symlink");
  return full;
}

void make_tree(const fs::path &root, const Json &fixture) {
  check(fs::create_directory(root), "Use a fresh tree fixture directory");
  const auto mode = required_text(fixture, "root");
  if (mode == "missing") return;
  if (mode == "file") {
    save(root / "input", "fixture\n");
    return;
  }
  check(mode == "directory" || mode == "symlink", "Unknown directory root fixture");
  const auto tree = root / (mode == "directory" ? "input" : "target");
  fs::create_directory(tree);
  if (mode == "symlink") fs::create_directory_symlink("target", root / "input");
  for (const auto &entry : fixture["directories"].items()) fs::create_directories(entry_path(tree, entry.text()));
  for (const auto &entry : fixture["files"].items()) {
    const auto path = entry_path(tree, entry.text());
    fs::create_directories(path.parent_path());
    save(path, "fixture\n");
  }
  for (const auto &entry : fixture["hardlinks"].items())
    fs::create_hard_link(entry_path(tree, required_text(entry, "target")), entry_path(tree, required_text(entry, "path")));
  for (const auto &entry : fixture["symlinks"].items())
    fs::create_symlink(required_text(entry, "target"), entry_path(tree, required_text(entry, "path")));
  for (const auto &entry : fixture["fifos"].items())
    check(mkfifo(entry_path(tree, entry.text()).c_str(), 0600) == 0, "Cannot create directory probe FIFO");
}

void prepare_input(const fs::path &root, const fs::path &corpus, const Json &fixture) {
  const auto kind = required_text(fixture, "root");
  if (kind != "archive" && kind != "malformed-archive") {
    make_tree(root, fixture);
    return;
  }
  const auto ref = fixture["archive"];
  const auto archive = fs::canonical(corpus / required_text(ref, "path"));
  const auto relative = archive.lexically_relative(corpus / "experiments");
  check(!relative.empty() && *relative.begin() != ".." && fs::is_regular_file(archive),
        "Archive fixture is outside the experiment volume");
  const auto data = read_file(archive, 2 * 1024 * 1024);
  check(sha256(data) == required_text(ref, "sha256"), "Archive fixture digest mismatch");
  check(fs::create_directory(root), "Use a fresh archive fixture directory");
  save(root / "input", data);
}

Json cases_for(const fs::path &program, const fs::path &work, const fs::path &corpus,
               const Json &cases, const std::string &effect) {
  check(cases.is_array() && cases.size() > 0 && cases.size() <= 16, "Invalid directory fixture count");
  auto observations = Json::array();
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const auto fixture = cases.at(i);
    const auto dir = work / std::to_string(i);
    fs::create_directories(dir / "out");
    prepare_input(dir / "tree", corpus, fixture);
    const auto kind = fixture["root"].text();
    const bool refused = kind == "missing" || kind == "file" || kind == "malformed-archive";
    const auto destination = required_text(fixture, "destination");
    check(destination == "existing" || destination == "absent", "Unknown destination state");
    const bool existing = destination == "existing";
    const auto output = dir / "out/result";
    constexpr auto sentinel = "unchanged\n";
    if (existing) save(output, sentinel);
    auto args = harness_sandbox_base();
    args.insert(args.end(), {"--ro-bind", program, "/program", "--ro-bind", dir / "tree", "/tree",
                            "--bind", dir / "out", "/out", "--chdir", "/tmp", "--",
                            "/program", "/tree/input", "/out/result"});
    const auto result = Process(args).finish(after_ms(10000));
    const auto name = required_text(fixture, "id");
    check(result.exit_code == (refused ? 1 : 0), "Wrong listing probe exit: " + effect + "/" + name + ": " + result.err);
    auto observation = object({{"case", Json::string(name)}, {"exit_code", Json::number(result.exit_code)}});
    if (refused) {
      check(existing ? read_file(output) == sentinel : !fs::exists(output), "Failed input modified the destination: " + name);
      observation.set("destination_preserved", Json::boolean(true));
    } else {
      const auto bytes = read_file(output, 65536);
      const auto expected = fixture["expected"][effect];
      check(expected.is_array() && canonical(Json::parse(bytes)) == canonical(expected),
            "Listing result differs from the frozen oracle: " + effect + "/" + name);
      observation.set("output_sha256", Json::string(sha256(bytes)));
    }
    observations.push(observation);
  }
  return observations;
}

Json listing_plan(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
                  const Json &row, const Json &pool, bool available) {
  check(fs::create_directories(dir), "Use a fresh planner output directory");
  const auto effect = required_text(row, "effect"), port = required_text(row, "from");
  const auto goal = object({{"outcome", row["effect"]}, {"parameters", Json::object()}, {"uncovered", Json::array()}});
  const auto result = emit_requirements(bundle, bin, dir, port.substr(3), "application/json", goal,
                                        pool, {}, {}, false, false);
  const auto plans = result["providers"];
  if (!available) {
    const auto gap = required_text(result["gaps"], "r");
    check(plans.is_array() && plans.size() == 0 && gap.find(effect) != gap.npos, "Unexpected qualified listing build");
    return object({{"status", Json::string("no_chain")}, {"diagnostic", Json::string(gap)}});
  }
  check(plans.is_array() && plans.size() == 1 && plans.at(0)["status"].text() == "complete", "Listing planner did not complete: " + effect);
  const auto plan = plans.at(0), steps = plan["plan"]["steps"];
  check(steps.size() == 2 && steps.at(0)["provider"].text() == row["id"].text() &&
            steps.at(0)["from"].text() == port && steps.at(0)["to"].text() == "strings" &&
            steps.at(1)["provider"].text() == "write_texts" && plan["typed_gaps"].size() == 0,
        "Wrong listing binding or destination in the plan: " + effect);
  return plan;
}

Json evaluate(const fs::path &bundle, const fs::path &bin, const fs::path &dir, const fs::path &corpus,
              const Json &row, const Json &pool, bool available,
              const Json &public_cases, const Json &private_cases) {
  const auto plan = listing_plan(bundle, bin, dir, row, pool, available);
  if (!available) return plan;
  const auto effect = required_text(row, "effect");
  compile(bundle, dir, plan);
  const auto program = dir / "program";
  auto receipt = object({{"status", Json::string("built")}, {"steps", plan["plan"]["steps"]},
                         {"program_sha256", Json::string(file_pin(program))},
                         {"source_sha256", Json::string(file_pin(dir / "component.hpp"))},
                         {"public_cases", cases_for(program, dir / "public", corpus, public_cases, effect)}});
  if (!private_cases.null()) receipt.set("private_cases", cases_for(program, dir / "private", corpus, private_cases, effect));
  return receipt;
}

Json regular_removals(const fs::path &bundle, const fs::path &bin, const fs::path &work,
                      const Json &rows, const Json &qualified, const Json &results,
                      const std::set<std::string> &admitted) {
  auto removals = Json::object();
  for (const auto &id : admitted) {
    auto reduced = Json::array();
    for (const auto &row : qualified.items())
      if (row["id"].text() != id) reduced.push(row);
    const auto dir = work / "removals" / id;
    const auto blocked = listing_plan(bundle, bin, dir / id, exact_row(rows, "id", id), reduced, false);
    auto survivors = Json::array();
    for (const auto &sibling : admitted) {
      if (sibling == id) continue;
      const auto replay = listing_plan(bundle, bin, dir / sibling, exact_row(rows, "id", sibling), reduced, true);
      const auto prior = results[sibling]["qualified"];
      check(canonical(replay["plan"]["steps"]) == canonical(prior["steps"]) &&
                sha256(required_text(replay, "source")) == prior["source_sha256"].text(),
            "Removing " + id + " changed sibling plan " + sibling);
      survivors.push(Json::string(sibling));
    }
    removals.set(id, object({{"blocked", blocked}, {"survivors", survivors}}));
  }
  return removals;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4 || argc == 5, "Usage: v5-directory-listing-trial CORPUS_MOUNT FIXTURE NEW_DIR [HELD_CASES]");
  const auto corpus = fs::canonical(argv[1]) / "unllm", work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh directory on the corpus volume");
  const auto fixture = Json::parse(read_file(argv[2], 65536));
  const bool archive_trial = fixture["schema"].text() == "unllm.archive-listing-cases/1";
  check(archive_trial || fixture["schema"].text() == "unllm.directory-listing-cases/1", "Wrong listing fixture schema");
  const auto qualification_source = fixture.contains("qualification_source")
      ? required_text(fixture, "qualification_source") : "detached";
  const bool exact_catalog = qualification_source == "qualified_catalog";
  const bool regular = qualification_source == "catalog" || exact_catalog;
  check((regular || qualification_source == "detached") &&
            (!regular || fixture["qualifications"].size() == 0), "Select one listing qualification source");
  const auto parent = open_package(corpus, fixture["catalog"]);
  const auto parent_pin = required_text(fixture["catalog"], "sha256");
  verify_bundle(parent.root, parent_pin);
  check(parent.manifest["schema"].text() == "unllm.staged-acquisition/1", "Expected a regular catalog");
  const auto active = corpus / "boilerplate/active/SHA256SUMS";
  const auto active_pin = file_pin(active);
  const auto bundle = parent.root / "bundle";
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto rows = parent.json("bundle/providers/contracts.json")["providers"];
  const auto writer = exact_row(rows, "id", "write_texts");
  auto raw = Json::array(), qualified = Json::array(), records = Json::array();
  raw.push(writer);
  qualified.push(writer);
  std::set<std::string> goals, admitted;
  for (const auto &entry : fixture["goals"].items()) {
    const auto id = entry.text();
    const auto row = exact_row(rows, "id", id);
    const auto port = row["from"].text();
    const bool supported = archive_trial ? port == "in:application/zip" || port == "in:application/x-tar"
                                         : port == "in:inode/directory" && row["effect"].text() == id;
    check(id.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == id.npos &&
              goals.insert(id).second && supported && row["effect"].is_string() && row["to"].text() == "strings" &&
              row["args"].is_array() && row["args"].size() == 0,
          "Invalid listing goal: " + id);
    raw.push(row);
  }
  check(!goals.empty() && goals.size() <= 8, "Invalid listing goal count");
  for (const auto &ref : fixture["qualifications"].items()) {
    const auto id = required_text(ref, "binding");
    check(goals.contains(id) && admitted.insert(id).second, "Invalid or duplicate directory qualification: " + id);
    const auto row = exact_row(rows, "id", id);
    const auto record = qualified_transform(parent, open_package(corpus, ref), row, parent_pin, active_pin);
    records.push(object({{"stage_sha256", ref["sha256"]}, {"record", record}}));
    qualified.push(row);
  }
  if (exact_catalog) {
    check(parent.manifest["baseline_sha256"].text() == active_pin, "Catalog belongs to a different active baseline");
    const QualifiedBindingView view(parent);
    PinnedDatabase db(parent.root / "contracts.sqlite", parent.pin("contracts.sqlite"));
    for (const auto &id : goals) {
      const auto row = exact_row(rows, "id", id);
      const auto selected = view.select(db.get(), rows, id, required_text(row, "from"),
                                        "strings", {"postconditions", "invariants"});
      if (selected.null()) continue;
      records.push(object({{"stage_sha256", selected["manifest_sha256"]}, {"record", selected["record"]}}));
      admitted.insert(id);
      qualified.push(selected["raw"]);
    }
  } else if (regular) {
    check(parent.manifest["baseline_sha256"].text() == active_pin, "Catalog belongs to a different active baseline");
    const auto contracts = parent.json("contracts.json");
    for (const auto &id : goals) {
      const auto row = exact_row(rows, "id", id);
      const auto hits = Json::parse(run({bin / "v5-contract-lookup", parent.root, parent_pin,
                                         required_text(row, "from"), "strings", "--binding", id,
                                         "postconditions", "invariants"}));
      check(hits.is_array() && hits.size() <= 1, "Ambiguous exact listing lookup: " + id);
      if (hits.size() == 0) continue;
      check(canonical(hits.at(0)) == canonical(row), "Exact listing lookup returned different bytes: " + id);
      const auto contract = exact_row(contracts, "provider_id", required_text(row, "brick"));
      check(contract["claims"]["postconditions"]["status"].text() == "observed" &&
                contract["claims"]["invariants"]["status"].text() == "observed",
            "Listing qualification disagrees with its projected claims: " + id);
      records.push(object({{"stage_sha256", Json::string(parent_pin)}, {"record", binding_record(parent, row, contract)}}));
      admitted.insert(id);
      qualified.push(row);
    }
  }
  const auto public_cases = fixture["cases"], private_cases = argc == 5 ? Json::parse(read_file(argv[4], 65536)) : Json{};
  auto results = Json::object();
  std::vector<fs::path> releases;
  for (const auto &id : goals) {
    const auto raw_dir = work / "raw" / id, qualified_dir = work / "qualified" / id;
    const auto row = exact_row(rows, "id", id);
    const auto raw_result = evaluate(bundle, bin, raw_dir, corpus, row, raw, true, public_cases, private_cases);
    releases.push_back(raw_dir / "program");
    const auto qualified_result = evaluate(bundle, bin, qualified_dir, corpus, row, qualified, admitted.contains(id), public_cases, private_cases);
    if (admitted.contains(id)) {
      releases.push_back(qualified_dir / "program");
      check(canonical(qualified_result) == canonical(raw_result), "Qualification changed the listing program or its outputs: " + id);
    }
    results.set(id, object({{"raw", raw_result}, {"qualified", qualified_result}}));
  }
  check(file_pin(active) == active_pin, "Active generation changed during the directory control");
  auto receipt = object({{"schema", Json::string(archive_trial ? "unllm.archive-listing-trial/1" : "unllm.directory-listing-trial/1")},
                               {"fixture_sha256", Json::string(file_pin(argv[2]))}, {"parent_sha256", Json::string(parent_pin)},
                               {"held_fixture_sha256", argc == 5 ? Json::string(file_pin(argv[4])) : Json{}},
                               {"active_sha256", Json::string(active_pin)}, {"admitted", records}, {"results", results}});
  if (regular) {
    receipt.set("qualification_source", Json::string(qualification_source));
    receipt.set("removals", regular_removals(bundle, bin, work, rows, qualified, results, admitted));
  }
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  for (const auto &program : releases) check(fs::remove(program), "Cannot release disposable listing test program");
  std::cout << "Listing plans and fixture outcomes verified\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
