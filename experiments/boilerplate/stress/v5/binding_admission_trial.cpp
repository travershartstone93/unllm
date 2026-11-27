#include "harness_sandbox.h"
#include "job_files.h"
#include "package_record.h"
#include "pinned_database.h"
#include <QByteArray>
#include <iostream>

namespace {
using namespace v5;

const fs::path source = UNLLM_SOURCE_DIR;

Json object(std::initializer_list<std::pair<std::string, Json>> fields) {
  auto result = Json::object();
  for (const auto &[name, value] : fields) result.set(name, value);
  return result;
}

std::string file_pin(const fs::path &path) {
  return sha256(read_file(path, 64 * 1024 * 1024));
}

struct Package {
  fs::path root;
  Json manifest;

  std::string pin(const std::string &file) const {
    return required_text(manifest["files"], file);
  }
  Json json(const std::string &file) const { return pinned_json(root / file, pin(file)); }
};

Package open_package(const fs::path &corpus, const Json &ref) {
  const auto experiments = corpus / "experiments/brick-miner";
  const auto root = fs::canonical(corpus / required_text(ref, "path"));
  check(root.string().starts_with(experiments.string() + "/"), "Package is outside the frozen miner archive");
  return {root, pinned_json(root / "manifest.json", required_text(ref, "sha256"))};
}

Json exact_row(const Json &rows, const std::string &field, const std::string &value) {
  Json result;
  for (const auto &row : rows.items()) {
    if (row[field].text() != value) continue;
    check(result.null(), "Duplicate catalog identity: " + value);
    result = row;
  }
  check(!result.null(), "Missing catalog identity: " + value);
  return result;
}

Json binding_record(const Package &parent, const Json &raw, const Json &contract) {
  const auto id = required_text(raw, "id");
  const auto key = object({{"component_id", raw["brick"]}, {"binding_id", raw["id"]},
                           {"from", raw["from"]}, {"to", raw["to"]}});
  const auto face = contract["interface"];
  const auto level = contract["qualification"]["level"];
  const auto header = std::string("headers/") + required_text(raw, "header");
  check(raw["brick"].text() == "x09" && contract["provider_id"].text() == raw["brick"].text() &&
            contract["schema"].text() == "unllm.brick-contract/1" &&
            contract["capability_id"].text() == id && level.text() == "ordinary-emission-tested" &&
            face["callable"].text() == raw["call"].text() &&
            face["structural_input"].text() == raw["from"].text() &&
            face["structural_output"].text() == raw["to"].text() &&
            face["parameters"].is_object() && face["parameters"].size() == 0 &&
            raw["args"].is_array() && raw["args"].size() == 0 &&
            contract["source"]["header"].text() == header &&
            contract["source"]["implementation_sha256"].text() == parent.pin("bundle/" + header) &&
            file_pin(parent.root / "bundle" / header) == parent.pin("bundle/" + header),
        "Contract does not bind the exact admitted callable: " + id);
  return object({{"key", key}, {"logical_id", Json::string(digest(key))},
                 {"binding_sha256", Json::string(digest(raw))}, {"effect", raw["effect"]},
                 {"call", raw["call"]}, {"header", raw["header"]},
                 {"header_sha256", contract["source"]["implementation_sha256"]},
                 {"contract_sha256", Json::string(record_hash(contract))}, {"qualification", level}});
}

std::vector<Json> columns(const Json &record) {
  const auto key = record["key"];
  return {record["logical_id"], key["component_id"], key["binding_id"], key["from"], key["to"],
          record["binding_sha256"], record["effect"], record["call"], record["header"],
          record["header_sha256"], record["contract_sha256"], record["qualification"]};
}

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

Database writable_copy(const fs::path &original, const fs::path &copy) {
  check(fs::copy_file(original, copy), "Expected a new private SQLite copy");
  sqlite3 *handle = nullptr;
  const int rc = sqlite3_open_v2(copy.c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr);
  Database db(handle, sqlite3_close);
  check(rc == SQLITE_OK, "Cannot open private SQLite copy");
  return db;
}

void insert_binding(sqlite3 *db, const Json &record) {
  auto statement = prepare(db, "INSERT INTO binding VALUES(?,?,?,?,?,?,?,?,?,?,?,?)");
  int column = 1;
  for (const auto &value : columns(record)) {
    if (value.null())
      check(sqlite3_bind_null(statement.get(), column) == SQLITE_OK, "Cannot store null effect");
    else
      bind_text(statement, column, value.text());
    ++column;
  }
  check(sqlite3_step(statement.get()) == SQLITE_DONE, sqlite3_errmsg(db));
}

bool lookup(sqlite3 *db, const Json &key, const Json &expected) {
  auto query = prepare(db, "SELECT * FROM binding WHERE component_id=? AND binding_id=? AND inport=? AND outport=?");
  int index = 1;
  for (const auto *part : {"component_id", "binding_id", "from", "to"})
    bind_text(query, index++, required_text(key, part));
  const auto rc = sqlite3_step(query.get());
  if (rc == SQLITE_DONE) return false;
  check(rc == SQLITE_ROW, "Binding lookup failed");
  const auto want = columns(expected);
  check(sqlite3_column_count(query.get()) == static_cast<int>(want.size()), "Unexpected binding projection schema");
  for (int i = 0; i < static_cast<int>(want.size()); ++i) {
    const auto type = sqlite3_column_type(query.get(), i);
    if (want[i].null()) {
      check(type == SQLITE_NULL, "Projected binding identity mismatch");
    } else {
      const auto *value = reinterpret_cast<const char *>(sqlite3_column_text(query.get(), i));
      check(type == SQLITE_TEXT && value != nullptr &&
                std::string_view(value, sqlite3_column_bytes(query.get(), i)) == want[i].text(),
            "Projected binding identity mismatch");
    }
  }
  check(sqlite3_step(query.get()) == SQLITE_DONE, "Ambiguous exact binding lookup");
  return true;
}

bool included(const Json &steps, const char *id) {
  for (const auto &step : steps.items())
    if (step["provider"].text() == id) return true;
  return false;
}

Json selected_plan(const fs::path &bundle, const fs::path &bin, const fs::path &work,
                   const Json &reader, const Json &sorter) {
  check(fs::create_directory(work), "Use a fresh plan directory");
  auto selected = Json::array();
  for (const auto &row : {reader, sorter})
    if (!row.null()) selected.push(row);
  save(work / "selected.json", canonical(selected));
  const auto goal = Json::parse(R"({"outcome":"sort_lines","parameters":{},"uncovered":[]})");
  // Select the reader through the reviewed view. Disable the same reader in
  // the default effect-free connector pool so removal cannot silently fall back.
  const auto result = emit_requirements(bundle, bin, work, "text/plain", "text/plain", goal,
                                        selected, "read_lines", "write_lines");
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
} // namespace

int main(int argc, char **argv) try {
  check(argc == 4, "Usage: v5-binding-admission-trial CORPUS_MOUNT FIXTURE NEW_DIRECTORY");
  const auto corpus = fs::canonical(argv[1]) / "unllm";
  const auto work = fs::absolute(argv[3]).lexically_normal();
  check(fs::canonical(work.parent_path()) == corpus / "experiments" && fs::create_directory(work),
        "Use a fresh trial directory on the corpus volume");
  const auto fixture_bytes = read_file(argv[2], 65536);
  const auto fixture = Json::parse(fixture_bytes);
  check(fixture["schema"].text() == "unllm.binding-admission-cases/1", "Wrong admission fixture");
  const auto parent = open_package(corpus, fixture["catalog"]);
  const auto detached = open_package(corpus, fixture["reader_stage"]);
  const auto parent_pin = required_text(fixture["catalog"], "sha256");
  const auto bundle = parent.root / "bundle";
  verify_bundle(parent.root, parent_pin);
  check(parent.manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            detached.manifest["schema"].text() == "unllm.binding-qualification-stage/1" &&
            detached.manifest["catalog_sha256"].text() == parent_pin, "Wrong reviewed stage parent");
  const auto active = corpus / "boilerplate/active";
  const auto active_target = fs::read_symlink(active);
  const auto active_pin = file_pin(active / "SHA256SUMS");
  check(detached.manifest["active_manifest_sha256"].text() == active_pin, "Active baseline differs from qualification");
  for (const auto &[file, pin] : detached.manifest["files"].members()) {
    const auto member = detached.root / file;
    check(fs::canonical(member) == member && fs::is_regular_file(member) && file_pin(member) == pin.text(),
          "Detached qualification artifact mismatch: " + file);
  }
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
    const auto read = lookup(db, reader["key"], reader) ? read_row : Json{};
    const auto sort = lookup(db, sorter["key"], sorter) ? sort_row : Json{};
    return selected_plan(bundle, bin, dir, read, sort);
  };
  const auto program_dir = work / "combined";
  const auto plan = from_projection(both.get(), program_dir);
  const auto steps = plan["plan"]["steps"];
  auto chain = Json::array();
  for (const auto &step : steps.items()) chain.push(step["provider"]);
  check(plan["status"].text() == "complete" &&
            canonical(chain) == R"(["read_lines","sort_lines","write_lines"])" &&
            plan["typed_gaps"].size() == 0, "Ordinary planner did not use both exact bindings");

  auto ablation = [&](const Json &removed, const Json &retained) {
    const auto name = required_text(removed["key"], "binding_id");
    const auto db_path = work / ("without-" + name + ".sqlite");
    {
      auto db = writable_copy(index, db_path);
      auto erase = prepare(db.get(), "DELETE FROM binding WHERE logical_id=?");
      bind_text(erase, 1, required_text(removed, "logical_id"));
      check(sqlite3_step(erase.get()) == SQLITE_DONE && sqlite3_changes(db.get()) == 1, "Exact removal failed");
    }
    PinnedDatabase projection(db_path, file_pin(db_path));
    check(!lookup(projection.get(), removed["key"], removed) &&
              lookup(projection.get(), retained["key"], retained), "Removing a binding also removed its sibling");
    const auto branch = work / ("without-" + name);
    const auto result = from_projection(projection.get(), branch);
    const auto used = result["plan"]["steps"];
    check(result["status"].text() != "complete" && !included(used, name.c_str()) &&
              !fs::exists(branch / "program"), "Omitted binding still produced a complete plan");
    return object({{"status", result["status"]}, {"steps", used}, {"gaps", result["typed_gaps"]},
                   {"diagnostic", result["gap"]}});
  };
  const auto no_reader = ablation(reader, sorter), no_sorter = ablation(sorter, reader);
  check(included(no_reader["steps"], "sort_lines") && no_reader["gaps"].size() == 1 &&
            no_reader["gaps"].at(0)["from"].text() == "in:text/plain" &&
            no_reader["gaps"].at(0)["to"].text() == "strings",
        "With the reader removed the plan should retain the sorter and its input gap");
  check(no_sorter["status"].text() == "no_chain" &&
            no_sorter["diagnostic"].text().find("No provider chain for requested outcomes:") == 0 &&
            no_sorter["diagnostic"].text().find("\"outcome\":\"sort_lines\"") != std::string::npos,
        "With the sorter removed the requested outcome should be unresolved");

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
  }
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
  save(work / "receipt.json", canonical(receipt) + "\n");
  flush_job_path(work / "receipt.json");
  flush_job_path(work, true);
  check(fs::remove(program), "Disposable trial program was not released");
  std::cout << "Two exact x09 bindings selected; five byte checks and two file-state checks passed\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
