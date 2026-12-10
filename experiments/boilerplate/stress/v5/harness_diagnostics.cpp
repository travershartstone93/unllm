#include "harness_diagnostics.h"
#include "capability_gap.h"
#include "measurement_diagnostic.h"

namespace v5 {
std::string diagnostic_artifact(const fs::path &work, const fs::path &relative,
                                Json &artifacts) {
  check(fs::is_regular_file(fs::symlink_status(work / relative)),
        "Invalid diagnostic artifact: " + relative.string());
  auto bytes = read_file(work / relative);
  artifacts.set(relative.string(), Json::string(sha256(bytes)));
  return bytes;
}

Json check_semantic_refusal(const Json &task, const std::string &catalog,
                           int exit_code, const Json &decision, const Json &gap,
                           const Json &emission) {
  const auto identity = admitted_identity(task);
  check(identity.is_object() && gap["schema"].text() == "unllm.capability-gap/1" &&
            gap["catalog_sha256"].text() == catalog && decision["package"].text() == catalog &&
            decision["task_sha256"].text() == digest(replay_admission(identity)) &&
            gap["gap_id"].text() == digest(identity) && gap["mining_authorized"].is_boolean() &&
            !gap["mining_authorized"].flag(),
        "Unbound capability-gap evidence");
  for (const auto &[field, value] : identity.members())
    check(canonical(gap[field]) == canonical(value), "Changed gap identity field: " + field);

  const auto diagnosis = gap["diagnosis"], eligible = decision["eligible"],
             considered = decision["considered"], unrecognized = decision["unrecognized"];
  check(diagnosis["scope"].text() == "qualified_direct_bindings" && eligible.is_array() &&
            considered.is_array() && unrecognized.is_array() &&
            diagnosis["complete_within_scope"].is_boolean() && decision["search_complete"].is_boolean() &&
            diagnosis["complete_within_scope"].flag() == decision["search_complete"].flag() &&
            canonical(diagnosis["candidates"]) == canonical(considered) &&
            canonical(diagnosis["unrecognized"]) == canonical(unrecognized),
        "Gap differs from recorded lookup decision");

  const auto kind = required_text(diagnosis, "kind"), route = required_text(diagnosis, "route"),
             choice = required_text(decision, "status");
  auto result = Json::object();
  std::string stage, observed;
  const auto aligned = aligned_values_task(task);
  const auto grouped = aligned_group_task(task);
  if (aligned) {
    const auto source = decision["aligned_values_lookup"];
    check(source["search_complete"].flag() &&
              canonical(task["operation"][aligned_values]) == canonical(source["required"]) &&
              canonical(source) == canonical(diagnosis["aligned_values_lookup"]) &&
              canonical(decision["record_side_selection"]) == canonical(diagnosis["record_side_selection"]),
          "Aligned input gap differs from the requested source and verified lookup");
  }
  if (grouped) {
    check(canonical(decision["group_reduction"]) == canonical(task["operation"][group_reduce]),
          "Group lookup changed the requested reduction");
    for (const auto *field : {"group_reduction", "conditional_interface_present",
                             "conditional_record_review", "input_record_claim_evidence",
                             "output_endpoint_evidence", "input_record_diagnostic"})
      check(canonical(decision[field]) == canonical(diagnosis[field]),
            std::string("Group gap differs from the lookup field: ") + field);
  }
  if (route == "intake" && (kind == "unsupported_semantics" || kind == "clarify")) {
    check(exit_code == 2 && choice == kind && emission.null(), "Intake refusal crossed planning");
    if (kind == "unsupported_semantics")
      check(unrecognized.size() != 0 && eligible.size() == 0, "Unsupported meaning has no witness");
    else
      (void)required_text(decision, "question");
    stage = "intake";
    observed = kind == "clarify" ? "clarification_required" : "unsupported";
  } else if (route == "catalog_review" && kind == "no_qualified_provider") {
    check(exit_code == 2 && choice == kind && emission.null() && decision["search_complete"].flag() &&
              (aligned || considered.size() == 0) && eligible.size() == 0 && unrecognized.size() == 0,
          "Missing provider lacks a complete scoped lookup");
    stage = "qualified_provider_lookup";
    const auto reader = decision["relation_reader_lookup"];
    if (reader.is_object()) {
      check(canonical(reader) == canonical(diagnosis["relation_reader_lookup"]),
            "Relational gap differs from the reader lookup");
      const auto typed = reader["qualified_typed_reader"];
      if (typed.is_object()) {
        check(typed["matches"].is_array() && !typed["matches"].size() && typed["selected"].null() &&
                  canonical(typed["required_scope"]) == canonical(task["input"][relation_scope]),
              "Typed relational gap changed the confirmed scope or selected a reader");
        stage = "qualified_typed_reader_lookup";
      }
    }
    if (aligned) {
      const auto source = decision["aligned_values_lookup"], records = decision["record_side_selection"];
      check(source["status"].text() == "no_qualified_provider" && source["connectors"].is_array() &&
                !source["connectors"].size() && records["status"].text() == "selected" &&
                records["search_complete"].flag() && records["eligible"].size() == (grouped ? 0 : 1),
            "Missing aligned reader lacks a selected record result and empty exact reader search");
      if (grouped)
        check(decision["conditional_record_review"]["status"].text() == "requires_emitted_argument_proof" &&
                  decision["input_record_claim_evidence"].is_object() &&
                  decision["output_endpoint_evidence"].is_object(),
              "Missing group input has no verified record prefix and output endpoint");
      stage = "qualified_aligned_input_lookup";
    }
    if (relational_update_task(task)) {
      const auto target = decision["destination_update_lookup"];
      const auto reader = decision["input_record_claim_evidence"];
      const auto prefix = decision["native_row_prefix"];
      check(target.is_object() && target["native_update_available"].is_boolean() &&
                !target["native_update_available"].flag() && reader.is_object() && prefix.is_object() &&
                canonical(target["contract"]) == canonical(task["operation"]["destination"]) &&
                canonical(target) == canonical(diagnosis["destination_update_lookup"]) &&
                canonical(reader) == canonical(diagnosis["input_record_claim_evidence"]) &&
                canonical(prefix) == canonical(diagnosis["native_row_prefix"]),
            "Destination miss lost the state contract or reviewed input prefix");
      stage = "qualified_destination_lookup";
    }
    observed = "construction_failure";
  } else if (stable_run_representatives_task(task) && route == "qualification" && kind == "missing_evidence") {
    const auto lookup = decision["sequence_file_lookup"];
    const auto transforms = lookup["eligible_transforms"];
    check(exit_code == 2 && choice == kind && emission.null() && decision["search_complete"].flag() &&
              !eligible.size() && !unrecognized.size() && transforms.is_array() &&
              lookup["transform_index_hits"].is_array() && lookup["reader_index_hits"].is_array() &&
              lookup["writer_index_hits"].is_array() &&
              canonical(lookup) == canonical(diagnosis["sequence_file_lookup"]) &&
              canonical(lookup["required_operation"]) == canonical(task["operation"]) &&
              canonical(lookup["writer_requirement"]) == canonical(task["output"][output_record_termination.key]),
          "Run selection refusal lost its exact lookup or source-linked operation");
    if (lookup["reader_status"].text() == "unverified") {
      (void)required_text(lookup, "reader_diagnostic");
      check(lookup["reader_proof"].null(), "Unverified LF reader carries a proof");
      stage = "reviewed_lf_reader";
    } else {
      check(lookup["reader_status"].text() == "reviewed_lf_framing" && lookup["reader_proof"].is_object(),
            "Missing LF reader proof");
      if (!transforms.size())
        stage = "qualified_run_transform_lookup";
      else {
        check(transforms.size() == 1 && (lookup["writer_status"].text() == "no_qualified_writer" ||
                  lookup["writer_status"].text() == "record_termination_unverified"),
              "LF writer refusal lacks a verified transform and a missing writer obligation");
        stage = "qualified_lf_writer";
      }
    }
    check(stage == lookup["first_failed_stage"].text(), "Run selection stopped at a different obligation");
    observed = "construction_failure";
  } else if (grouped && route == "qualification" && kind == "missing_evidence") {
    const auto source = decision["aligned_values_lookup"];
    check(exit_code == 2 && choice == kind && emission.null() && decision["search_complete"].flag() &&
              !eligible.size() && !unrecognized.size(),
          "Missing group evidence does not match a scoped refusal");
    const auto conditional = decision["conditional_record_review"];
    check(conditional.is_object() && conditional["status"].text() != "requires_emitted_argument_proof" &&
              decision["input_record_claim_evidence"].is_object() &&
              decision["output_endpoint_evidence"].is_object() &&
              source["status"].text() == "verified_available" && source["proof"].is_object(),
          "Missing conditional transform is not isolated from the verified endpoints");
    stage = "qualified_conditional_transform_lookup";
    observed = "construction_failure";
  } else if (route == "catalog_review" && kind == "missing_operation") {
    const auto required = required_file_operation(task);
    const auto reader = decision["input_reader_availability"];
    check(exit_code == 2 && choice == kind && emission.null() && decision["search_complete"].flag() &&
              eligible.size() == 0 && unrecognized.size() == 0 && required.is_object() &&
              canonical(required) == canonical(decision["required_operation"]) &&
              canonical(required) == canonical(diagnosis["required_operation"]) &&
              canonical(reader) == canonical(diagnosis["input_reader_availability"]),
          "Missing operation differs from the required typed operation or scoped lookup");
    for (const auto &candidate : considered.items()) {
      const auto mismatch = candidate["mismatches"];
      check(mismatch.is_array() && mismatch.size(), "Missing operation has a candidate with unresolved evidence");
    }
    if (reader["status"].text() == "verified_available") {
      const auto proof = reader["proof"];
      check(proof["domain"].text() == task["input"]["domain"].text() &&
                proof["evidence"].is_object() && proof["evidence"].size(),
            "Missing operation has unbound reader availability");
      (void)required_text(proof, "connector");
      (void)required_text(proof, "contract_sha256");
    } else {
      check(reader["status"].text() == "unverified", "Missing operation has no reader availability status");
      (void)required_text(reader, "diagnostic");
    }
    stage = "qualified_operation_lookup";
    observed = "construction_failure";
  } else if (route == "construction" && kind == "planning_failed") {
    check(exit_code == 1 && choice == "selected" && decision["search_complete"].flag() &&
              eligible.size() == 1 && considered.size() > 0 && unrecognized.size() == 0,
          "Planning refusal has no selected provider");
    const auto providers = emission["providers"];
    check(providers.is_array() && providers.size() == 1, "Planning refusal has no inspectable plan");
    const auto plan = providers.at(0), holes = plan["plan"]["holes"];
    check(plan["status"].text() == "partial" && holes.is_array() && holes.size() > 0 &&
              plan["typed_gaps"].is_array() && plan["typed_gaps"].size() == holes.size(),
          "Planning refusal has no typed hole");
    for (std::size_t i = 0; i < holes.size(); ++i) {
      const auto hole = holes.at(i), typed = plan["typed_gaps"].at(i);
      for (const auto *port : {"from", "to"})
        check(required_text(hole, port) == required_text(typed, port), "Inconsistent typed hole");
    }
    result.set("holes", holes);
    stage = "port_planning";
    observed = "construction_failure";
  } else {
    throw Unsupported("Unsupported or inconsistent capability-gap diagnosis");
  }
  result.set("first_failed_stage", Json::string(stage));
  result.set("observed_status", Json::string(observed));
  result.set("diagnosis", diagnosis);
  result.set("gap_id", gap["gap_id"]);
  result.set("goal_id", gap["goal_id"]);
  result.set("obligation_ids", gap["obligation_ids"]);
  result.set("application_delivered", Json::boolean(false));
  return result;
}

Json check_typed_compile_refusal(const fs::path &work, const Json &inputs,
                                 Json &artifacts) {
  auto read = [&](const fs::path &relative) {
    return Json::parse(diagnostic_artifact(work, relative, artifacts));
  };
  const auto trial = read("trial/receipt.json");
  check(trial["schema"].text() == "unllm.typed-measurement-trial/1", "Unknown measurement trial receipt");
  for (const auto *key : {"catalog_sha256", "byte_fixture_sha256", "checksum_fixture_sha256"})
    check(required_text(trial, key) == required_text(inputs, key), "Measurement receipt pin mismatch");

  const auto emission = read("trial/byte-plan/emission.json");
  const auto providers = emission["providers"];
  check(providers.is_array() && providers.size() == 1, "Wrong-wire trial has no unique plan");
  const auto plan = providers.at(0), ir = plan["integration_ir"], wrong = trial["wrong_edge"];
  check(plan["status"].text() == "complete" && plan["plan"]["status"].text() == "complete" &&
            plan["plan"]["holes"].is_array() && !plan["plan"]["holes"].size() &&
            plan["typed_gaps"].is_array() && !plan["typed_gaps"].size() &&
            plan["uncovered"].is_array() && !plan["uncovered"].size() && ir.is_object() &&
            digest(ir) == required_text(wrong, "integration_ir_sha256") &&
            wrong["runtime_header_sha256"].text() == inputs["runtime_header_sha256"].text() &&
            wrong["integration_ir_sha256"].text() == trial["bytes"]["integration_ir_sha256"].text(),
        "Compilation result is not attached to the complete byte-length plan");

  const fs::path project = "trial/wrong-edge/project";
  const auto map = read(project / "source-map.json");
  check(map["file"].text() == "app.cpp" && map["lowering"].text() == "measurement_to_json" &&
            canonical(map) == canonical(wrong["source_map"]) &&
            canonical(read(project / "manifest.json")) == canonical(wrong),
        "Wrong-edge source map does not belong to the trial");
  const auto source = diagnostic_artifact(work, project / "app.cpp", artifacts);
  const auto sarif = diagnostic_artifact(work, project / "diagnostics.sarif", artifacts);
  const auto compiler = read(project / "compiler-result.json");
  check(compiler["schema"].text() == "unllm.cpp-compile-observation/1" &&
            compiler["source"].text() == "app.cpp" && compiler["exit_code"].is_integer() &&
            compiler["exit_code"].integer() == 1 && compiler["source_sha256"].text() == sha256(source) &&
            compiler["diagnostic_sha256"].text() == sha256(sarif), "Missing bound compiler refusal");

  const auto produced = map["producer"]["port"], required = map["consumer"]["required_port"];
  const auto steps = ir["steps"];
  check(steps.is_array() && steps.size() >= 2, "Wrong-wire plan is missing typed steps");
  const auto origin = steps.at(steps.size() - 2), destination = steps.at(steps.size() - 1);
  check(produced["binding"].text() == origin["id"].text() && produced["provider"].text() == origin["brick"].text() &&
            map["consumer"]["binding"].text() == destination["id"].text() &&
            map["consumer"]["component"].text() == destination["brick"].text() &&
            canonical(produced) == canonical(trial["bytes"]["source_map"]["producer"]["port"]) &&
            canonical(required) == canonical(trial["checksum"]["source_map"]["consumer"]["required_port"]) &&
            required_text(produced, "role") != required_text(required, "role"),
        "Source map changed the planned measurement binding");
  const auto mapped = map_measurement_errors(map, Json::parse(sarif), sha256(source));
  check(canonical(mapped) == canonical(wrong["mapped_errors"]) &&
            wrong["stale_source_map"].text() == "rejected", "Compiler location differs from the checked source map");

  for (const auto *name : {"app.o", "link.log", "program"})
    check(fs::symlink_status(work / project / name).type() == fs::file_type::not_found,
          "Wrong-wire trial crossed the compile boundary");
  for (std::size_t i = 0; i < steps.size(); ++i)
    check(fs::is_regular_file(fs::symlink_status(work / project / ("step_" + std::to_string(i) + ".o"))),
          "Wrong-wire trial did not compile all provider objects");
  check(trial["byte_checks"].size() == 6 && trial["checksum_checks"].size() == 10,
        "Incomplete positive measurement controls");
  for (const auto *name : {"bytes", "checksum"}) {
    const auto binary = fs::path("trial") / name / "project/program";
    check(sha256(diagnostic_artifact(work, binary, artifacts)) == required_text(trial[name], "binary_sha256"),
          "Measurement control binary differs from its receipt");
  }

  auto observed = Json::object();
  observed.set("first_failed_stage", Json::string("cpp_compile"));
  observed.set("observed_status", Json::string("construction_failure"));
  observed.set("kind", Json::string("typed_wire_mismatch"));
  observed.set("compiler_exit_code", compiler["exit_code"]);
  observed.set("source_map", map);
  observed.set("compiled_provider_objects", Json::number(steps.size()));
  observed.set("mapped_errors", Json::number(mapped.size()));
  observed.set("companion_checks", Json::number(16));
  observed.set("application_delivered", Json::boolean(false));
  return observed;
}
} // namespace v5
