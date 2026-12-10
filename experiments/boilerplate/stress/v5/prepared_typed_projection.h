#pragma once

#include "binding_qualification.h"
#include "relational_typed_projection.h"

namespace v5 {
inline constexpr char prepared_row_abi[] = "unllm.typed-row-trial/1";
inline constexpr char prepared_row_header[] = "typed_row_trial_v1.hpp";

struct PreparedTypedProjection {
  Json decision, binding, manifest;
  fs::path candidate_manifest, compiler;

  bool selected() const { return binding.is_object(); }
};

inline Json typed_projection_trial_scope() {
  return Json::parse(R"({
    "access":"read_only",
    "file_type":"regular",
    "file_format":"stable_rollback_database",
    "sidecars":"absent",
    "concurrent_writers":"absent",
    "schema":"main",
    "relation":"stored_table",
    "columns":{"min":1,"max":16,"names":"ascii_identifier"},
    "storage_classes":["integer","text","null"],
    "ordering":"unspecified"
  })");
}

inline void verify_typed_projection_material(PreparedTypedProjection &result,
                                             const std::string &candidate_pin,
                                             const std::string &qualified_gap,
                                             const fs::path &archived_directory = {}) {
  using namespace binding_admission;
  check(result.candidate_manifest.is_absolute() &&
            fs::canonical(result.candidate_manifest) == result.candidate_manifest &&
            result.candidate_manifest.filename() == "manifest.json",
        "Expected a pinned prepared candidate manifest");
  result.manifest = pinned_json(result.candidate_manifest, candidate_pin);
  const auto files = result.manifest["files"], row = result.binding;
  check(result.manifest["schema"].text() == "brick-miner.prepared-sqlite-projection/1" &&
            result.manifest["build_scope"].text() == "compile-link-only" &&
            result.manifest["gap_id"].text() == qualified_gap &&
            result.manifest["reader_invocations"].is_integer() &&
            result.manifest["reader_invocations"].integer() == 0 && files.is_object() &&
            row["candidate_sha256"].text() == candidate_pin &&
            row["callable"].text() == "unllm_row_trial_v1::read_projection",
        "Prepared declaration differs from the candidate or trial ABI");
  const auto directory = result.candidate_manifest.parent_path();
  const auto lib = required_text(row, "library");
  check(fs::path(lib).filename() == lib && lib.starts_with("lib") && lib.ends_with(".so") &&
            lib.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == lib.npos &&
            required_text(row, "library_sha256") == required_text(files, lib) &&
            required_text(row, "header_sha256") == required_text(files, prepared_row_header) &&
            required_text(row, "sqlite_runtime_sha256") == required_text(files, "runtime/lib/libsqlite3.so.0"),
        "Prepared ABI or runtime pin differs from the candidate manifest");
  for (const auto &[member, pin] : files.members()) {
    const fs::path relative(member);
    const auto path = directory / relative;
    check(!relative.empty() && !relative.is_absolute() && relative == relative.lexically_normal() &&
              *relative.begin() != ".." && fs::canonical(path) == path && fs::is_regular_file(path) &&
              file_pin(path) == pin.text(),
          "Prepared candidate member differs: " + member);
  }
  const auto evidence = pinned_json(directory / "build-inputs.json", required_text(files, "build-inputs.json"));
  result.compiler = "/usr/bin/g++-15";
  (void)required_text(evidence["tools"], result.compiler.string());
  for (const auto *group : {"tools", "native_dependencies", "compiler_headers", "link_files"}) {
    const auto pins = evidence[group];
    check(pins.is_object() && pins.size() > 0, "Missing prepared build pin set");
    for (const auto &[member, pin] : pins.members()) {
      const fs::path path(member);
      check(path.is_absolute(), "Expected an absolute candidate build pin");
      if (!archived_directory.empty() && !path.string().starts_with("/usr/")) {
        const auto relative = path.lexically_relative(archived_directory);
        check(!relative.empty() && relative != "." && *relative.begin() != ".." &&
                  required_text(files, relative.generic_string()) == pin.text(),
              "Qualified build input did not move with the candidate: " + member);
        continue;
      }
      const auto canonical = fs::canonical(path);
      check((canonical.string().starts_with("/usr/") ||
                canonical.string().starts_with(directory.string() + "/")) &&
                fs::is_regular_file(canonical) && file_pin(canonical) == pin.text(),
            "Prepared candidate build input differs: " + member);
    }
  }
  result.decision.set("selected_declaration", row);
  result.decision.set("toolchain", object({
      {"compiler", Json::string(result.compiler.string())},
      {"compiler_sha256", evidence["tools"][result.compiler.string()]},
      {"build_inputs_sha256", files["build-inputs.json"]},
      {"native_dependencies", evidence["native_dependencies"]}}));
}

inline PreparedTypedProjection plan_prepared_projection(const Json &task, const Json &identity,
                                                        const Json &lookup, const Json &profile,
                                                        const std::string &profile_pin) {
  using namespace binding_admission;
  fields_only(profile, {"schema", "build_scope", "origin_catalog_sha256", "task_sha256", "gap_id",
                        "scope", "candidate", "bindings"});
  const auto edge = lookup["relation_reader_lookup"];
  check(profile["schema"].text() == "unllm.typed-projection-preparation/1" &&
            profile["build_scope"].text() == "compile-link-only" &&
            relational_report_task(task) && task["input_type"].text() == sqlite_relation_media &&
            !identity.null() && edge.is_object() && edge["access"].text() == "read_only" &&
            lookup["status"].text() == "no_qualified_provider" && lookup["search_complete"].flag() &&
            profile["origin_catalog_sha256"].text() == lookup["package"].text() &&
            profile["task_sha256"].text() == lookup["task_sha256"].text() &&
            profile["gap_id"].text() == digest(identity),
        "Preparation does not bind the admitted read-only relational gap");
  check(canonical(profile["scope"]) == canonical(typed_projection_trial_scope()),
        "Prepared projection needs its explicit restricted trial scope");
  const auto binding_rows = profile["bindings"], candidate = profile["candidate"];
  fields_only(candidate, {"path", "sha256"});
  check(binding_rows.is_array() && binding_rows.size() <= 16, "Invalid prepared binding inventory");
  PreparedTypedProjection result;
  result.decision = object({
      {"profile_sha256", Json::string(profile_pin)}, {"candidate", candidate},
      {"scope", profile["scope"]}, {"public_admission", Json::boolean(false)},
      {"runtime_authorized", Json::boolean(false)}, {"application_delivered", Json::boolean(false)}});
  std::set<std::string> bindings;
  for (const auto &row : binding_rows.items()) {
    fields_only(row, {"id", "from", "to", "access", "abi", "callable", "header_sha256",
                      "library", "library_sha256", "sqlite_runtime_sha256", "candidate_sha256"});
    const auto id = required_text(row, "id");
    check(bindings.insert(id).second, "Duplicate prepared declaration");
    if (row["from"].text() != edge["from"].text() || row["to"].text() != edge["to"].text() ||
        row["access"].text() != edge["access"].text() || row["abi"].text() != prepared_row_abi)
      continue;
    check(result.binding.null(), "Ambiguous prepared typed projection");
    result.binding = row;
  }
  if (!result.selected()) {
    result.decision.set("status", Json::string("no_prepared_binding"));
    return result;
  }

  result.candidate_manifest = required_text(candidate, "path");
  const auto candidate_pin = required_text(candidate, "sha256");
  verify_typed_projection_material(result, candidate_pin, required_text(profile, "gap_id"));
  result.decision.set("status", Json::string("selected_for_compile_only"));
  return result;
}

inline Json emit_prepared_projection(const Json &task, const PreparedTypedProjection &reader,
                                     const fs::path &dir, bool qualified = false) {
  using namespace binding_admission;
  const auto lowered = row_pipeline::lower(task);
  const auto &binding = reader.binding;
  auto source = emit_typed_row_report(task);
  source += "\ninline void component_0(const char* input, const char* output) {\n"
            "  component_0(&" + required_text(binding, "callable") + ", input, output);\n}\n";
  auto steps = Json::array(), headers = Json::array(), plans = Json::array();
  steps.push(object({{"from", binding["from"]}, {"to", binding["to"]},
                     {"prepared_declaration", binding}}));
  if (qualified) steps.at(0).set("qualified_binding", reader.decision["qualified_record"]);
  for (const auto &stage : lowered.stages.items())
    steps.push(object({{"from", Json::string("rows")}, {"to", Json::string("rows")},
                       {"implementation", Json::string("native_row_stage")}, {"stage", stage}}));
  steps.push(object({{"from", Json::string("rows")},
                     {"to", Json::string("out:" + required_text(task, "output_type"))},
                     {"implementation", Json::string("native_ascii_tsv")}, {"format", task["operation"]["format"]}}));
  headers.push(Json::string(prepared_row_header));
  const auto plan = object({
      {"status", Json::string("complete")}, {"source", Json::string(source)},
      {"bricks", Json::array()}, {"headers", headers}, {"uncovered", Json::array()},
      {"plan", object({{"kind", Json::string(qualified ? "qualified_typed_projection" : "prepared_typed_projection")},
                       {"status", Json::string("complete")}, {"steps", steps},
                       {"projection", task["operation"]["source"]}})}});
  plans.push(plan);
  save(dir / "emission.json", canonical(object({{"providers", plans}})));
  return plan;
}

inline Args stage_prepared_projection(const PreparedTypedProjection &reader, const fs::path &dir) {
  using binding_admission::file_pin;
  const auto src = reader.candidate_manifest.parent_path();
  const auto staged = dir / "prepared-reader";
  const auto lib = required_text(reader.binding, "library");
  for (const auto &member : {std::string(prepared_row_header), lib, std::string("runtime/lib/libsqlite3.so.0")}) {
    const auto output = (member == prepared_row_header ? dir : staged) / member;
    fs::create_directories(output.parent_path());
    fs::copy_file(src / member, output);
    check(file_pin(output) == required_text(reader.manifest["files"], member),
          "Copied prepared reader input differs: " + member);
  }
  return {"-pipe", "-Os", "-DUNLLM_REQUIRE_DISTINCT_IO", "-Wl,--no-undefined,-z,now",
          "-Wl,-rpath,$ORIGIN/prepared-reader:$ORIGIN/prepared-reader/runtime/lib",
          "-Wl,--no-as-needed", "prepared-reader/" + lib, "prepared-reader/runtime/lib/libsqlite3.so.0",
          "-Wl,--as-needed"};
}
} // namespace v5
