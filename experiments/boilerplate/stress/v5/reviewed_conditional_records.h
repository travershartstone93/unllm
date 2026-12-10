#pragma once

#include "binding_qualification.h"
#include "semantic_task.h"

namespace v5 {
using binding_admission::Package;

struct ConditionalRecords {
  Json selected;
  VerifiedFileProvider provider;
};

inline Json conditional_return_authority(const fs::path &path, const std::string &pin) {
  const auto handoff = pinned_json(path, pin);
  const auto package = fs::path(required_text(handoff, "package"));
  const auto receipt_path = package.parent_path() / "receipt.json";
  const auto view_path = package / "conditional-bindings.json";
  check(handoff["schema"].text() == "unllm.conditional-family-queue-return/1" &&
            handoff["status"].text() == "verified" &&
            handoff["receipt"].text() == receipt_path.string() &&
            handoff["conditional_bindings"].text() == view_path.string(),
        "Unsupported conditional family handoff");
  const auto receipt = pinned_json(receipt_path, required_text(handoff, "receipt_sha256"));
  check(receipt["schema"].text() == "unllm.conditional-family-return-receipt/1" &&
            receipt["status"].text() == "verified" &&
            receipt["manifest_sha256"].text() == required_text(handoff, "manifest_sha256") &&
            receipt["conditional_bindings_sha256"].text() == required_text(handoff, "conditional_bindings_sha256") &&
            canonical(receipt["production_activation"]) == "false",
        "Conditional receipt differs from its pinned handoff");
  return binding_admission::object({
      {"handoff_sha256", Json::string(pin)}, {"handoff", handoff}, {"receipt", receipt}});
}

inline std::string conditional_member_bytes(const Package &package, const std::string &name,
                                            const std::string &pin) {
  const fs::path relative(name);
  const auto path = package.root / relative;
  check(!relative.empty() && !relative.is_absolute() && relative.lexically_normal() == relative &&
            *relative.begin() != ".." && fs::canonical(path) == path &&
            fs::is_regular_file(path) && package.pin(name) == pin,
        "Conditional member path or manifest pin differs: " + name);
  auto bytes = read_file(path, 64 * 1024 * 1024);
  check(sha256(bytes) == pin, "Conditional member digest differs: " + name);
  return bytes;
}

inline void verify_conditional_environment(const Json &build, const std::string &compiler) {
  check(build["compiler_sha256"].text() == compiler &&
            build["system_headers"].is_object() && build["system_headers"].size() &&
            build["resolved_libraries"].is_object() && build["resolved_libraries"].size(),
        "Conditional ABI lacks tested toolchain and runtime evidence");
  auto verify = [](const std::string &path, const std::string &pin) {
    check(path.starts_with("/usr/") && fs::path(path).lexically_normal() == path &&
              binding_admission::file_pin(path) == pin,
          "Conditional build environment differs: " + path);
  };
  for (const auto &[path, pin] : build["system_headers"].members())
    verify(path, pin.text());
  for (const auto &[_, library] : build["resolved_libraries"].members())
    verify(required_text(library, "path"), required_text(library, "sha256"));
}

inline VerifiedFileProvider verify_conditional_provider(const Package &package, const Json &member,
                                                        const Json &ordinary_rows) {
  const auto raw = member["binding"], component = member["component"];
  const auto id = required_text(raw, "id"), owner = required_text(raw, "brick");
  const auto key = binding_admission::object({
      {"binding_id", raw["id"]}, {"component_id", raw["brick"]},
      {"from", raw["from"]}, {"to", raw["to"]}});
  const auto logical = digest(key);
  check(member["logical_id"].text() == logical &&
            canonical(member["key"]) == canonical(key) &&
            member["binding_sha256"].text() == digest(raw),
        "Conditional logical ID or raw row differs");
  check(std::ranges::none_of(ordinary_rows.items(), [&](const Json &row) {
          return row["id"].text() == id || row["brick"].text() == owner;
        }), "Conditional binding shadows an ordinary provider");
  const auto abi = member["abi"];
  const auto compiler = required_text(abi, "compiler_sha256");
  check(abi["call"].text() == required_text(raw, "call") &&
            canonical(abi["argument_count"]) == "1" &&
            abi["input_port"].text() == "strings" && raw["from"].text() == "strings" &&
            abi["output_port"].text() == "strings" && raw["to"].text() == "strings" &&
            abi["parameter_cpp_type"].text() == "const std::vector<std::string>&" &&
            abi["return_cpp_type"].text() == "std::vector<std::string>" &&
            binding_admission::matches_arguments(raw, Json::object()) &&
            binding_admission::file_pin("/usr/bin/c++") == compiler,
        "Conditional callable, ABI or compiler differs");
  const auto header = required_text(raw, "header"), effect = required_text(raw, "effect");
  check(header.ends_with(".hpp") && header.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == header.npos &&
            !fs::exists(package.root / "bundle/providers" / header) &&
            !fs::exists(package.root / "bundle/headers" / header),
        "Conditional implementation header is invalid or shadows the ordinary bundle");
  const auto prefix = "conditional/" + logical + "/";
  const auto implementation = member["implementation"];
  const auto header_path = prefix + "headers/" + header;
  const auto header_pin = required_text(implementation, "sha256");
  const auto contract_path = prefix + "contract.json";
  check(implementation["path"].text() == header_path &&
            member["contract"].text() == contract_path,
        "Conditional implementation or contract path differs");
  auto header_bytes = conditional_member_bytes(package, header_path, header_pin);
  const auto contract = Json::parse(conditional_member_bytes(
      package, contract_path, required_text(member, "producer_contract_sha256")));
  const auto face = contract["interface"], source = contract["source"];
  const auto origin = member["source"], provenance = component["provenance"];
  const auto declaration = member["declaration"];
  check(component["id"].text() == owner && component["operation"].text() == effect &&
            component["header"].text() == header && component["source"].text() == "headers/" + header &&
            component["packages"].is_array() && component["packages"].size() &&
            contract["schema"].text() == "unllm.brick-contract/1" &&
            contract["provider_id"].text() == owner && contract["capability_id"].text() == effect &&
            contract["qualification"]["level"].text() == "ordinary-emission-tested" &&
            face["callable"].text() == raw["call"].text() && face["parameters"].is_object() &&
            !face["parameters"].size() && face["structural_input"].text() == raw["from"].text() &&
            face["structural_output"].text() == raw["to"].text() &&
            source["header"].text() == component["source"].text() &&
            source["implementation_sha256"].text() == header_pin &&
            provenance["implementation_sha256"].text() == header_pin &&
            required_text(source, "id") == required_text(origin, "id") &&
            source["id"].text() == provenance["source_id"].text() &&
            required_text(source, "archive_sha256") == required_text(origin, "sha256") &&
            source["archive_sha256"].text() == provenance["archive_sha256"].text() &&
            source["revision"].text() == origin["version"].text() &&
            source["revision"].text() == provenance["revision"].text() &&
            digest(declaration) == required_text(provenance, "declaration_sha256") &&
            required_text(declaration, "header_sha256") ==
                required_text(origin["installed_members"][required_text(declaration, "member")], "installed_sha256") &&
            origin["runtime_state"].text() == "matched",
        "Conditional producer contract, source or implementation differs");

  const auto closure = member["closure"], witness_pins = member["witnesses"];
  check(closure.is_object() && closure.size() && witness_pins.is_object() && witness_pins.size(),
        "Missing conditional closure or observations");
  for (const auto &[path, sha] : closure.members()) {
    check(path.starts_with(prefix), "Conditional closure crosses its exact binding");
    (void)conditional_member_bytes(package, path, sha.text());
  }
  const auto evidence_prefix = "evidence/family-batch/" + id + "/";
  for (const auto &[path, sha] : witness_pins.members()) {
    check(path.starts_with(evidence_prefix), "Conditional observation crosses its exact binding");
    (void)conditional_member_bytes(package, path, sha.text());
  }
  auto evidence = [&](const std::string &name) {
    const auto path = evidence_prefix + name;
    return pinned_json(package.root / path, required_text(witness_pins, path));
  };
  const auto producer = evidence("result.json");
  const auto independent = evidence("standalone.json");
  const auto staged = evidence("integration.json")["arms"]["staged"];
  const auto facts = contract["claims"]["postconditions"]["evidence"];
  const auto programs = pinned_json(package.root / (prefix + "tested-programs.json"),
                                    required_text(closure, prefix + "tested-programs.json"));
  check(producer["capability"].text() == effect &&
            canonical(producer["declaration"]) == canonical(declaration) &&
            canonical(producer["source"]) == canonical(origin) &&
            required_text(producer["profile"], "description") == required_text(face, "semantic_output") &&
            contract["qualification"]["independent"].text() == evidence_prefix + "standalone.json" &&
            contract["qualification"]["integration"].text() == evidence_prefix + "integration.json" &&
            contract["claims"]["postconditions"]["status"].text() == "observed" &&
            facts.is_array() && facts.size() >= 2 &&
            std::ranges::all_of(facts.items(),
                [&](const Json &ref) { return witness_pins.contains(ref.text()); }),
        "Conditional transform lacks exact observed postconditions");
  check(record_hash(independent["build"]) == required_text(abi, "direct_build_sha256") &&
            record_hash(staged["build"]) == required_text(abi, "ordinary_build_sha256") &&
            canonical(programs["program_sha256"]) == canonical(abi["program_sha256"]) &&
            independent["binary_sha256"].text() == required_text(abi["program_sha256"], "direct") &&
            staged["binary_sha256"].text() == required_text(abi["program_sha256"], "staged/program"),
        "Conditional ABI does not match the tested programs");
  const auto cases = evidence("cases.json");
  const auto standalone = independent["observations"], ordinary = staged["observations"];
  check(cases.is_array() && cases.size() && cases.size() == standalone.size() &&
            cases.size() == ordinary.size() && staged["chain"].is_array() &&
            staged["chain"].size() == 3 && staged["chain"].at(1).text() == id,
        "Conditional observations do not exercise the requested call");
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const auto input = cases.at(i)["records"], output = cases.at(i)["json"];
    check(input.is_array() && output.is_array() && input.size() == output.size() &&
              canonical(standalone.at(i)) == canonical(output) && ordinary.at(i).text() == digest(output),
          "Conditional observations do not preserve one result per record in order");
  }
  verify_conditional_environment(independent["build"], compiler);
  verify_conditional_environment(staged["build"], compiler);
  return {raw, component, std::move(header_bytes)};
}

inline Json review_conditional_records(const Package &package, const std::string &pin,
                                       const Json &task, const Json &authority, const Json &ordinary_rows,
                                       ConditionalRecords &result) {
  const auto requested = task["operation"][record_preprocess.key];
  auto review = binding_admission::object({
      {"required", requested}, {"obligations", task["admission"][record_preprocess.obligations]}});
  auto finish = [&](const char *status) {
    review.set("status", Json::string(status));
    return review;
  };
  if (authority.null()) return finish("conditional_authority_required");
  const auto view = package.manifest["interfaces"]["conditional_bindings"];
  const auto handoff = authority["handoff"], receipt = authority["receipt"];
  const auto lineage = receipt["lineage"];
  if (pin == lineage["predecessor_manifest_sha256"].text() && view.null())
    return finish("conditional_view_unavailable");
  check(!view.null() && handoff["manifest_sha256"].text() == pin &&
            required_text(handoff, "package") == package.root.string() &&
            canonical(view) == canonical(lineage) &&
            view["schema"].text() == "unllm.conditional-family-bindings/1" &&
            view["document"].text() == "conditional-bindings.json" &&
            view["ordinary_lookup"].text() == "excluded",
        "Conditional view is not authorized for this catalog");
  const auto document = Json::parse(conditional_member_bytes(
      package, "conditional-bindings.json", required_text(handoff, "conditional_bindings_sha256")));
  for (const auto &[name, value] : view.members())
    check(canonical(document[name]) == canonical(value), "Conditional view lineage differs");
  const auto members = document["members"];
  check(members.is_array() && members.size() && members.size() <= 64 &&
            canonical(receipt["conditional_members"]) == canonical(Json::number(members.size())),
        "Invalid conditional candidate inventory");
  Json selected;
  auto considered = Json::array();
  for (const auto &member : members.items()) {
    const auto in = member["input"], out = member["output"];
    if (out["role"].text() != requested["role"].text()) continue;
    considered.push(member["logical_id"]);
    if (in["role"].text() != task["input"]["role"].text() || in["role_status"].text() != "observed" ||
        in["cardinality"].text() != task["input"]["cardinality"].text() ||
        in["cardinality_status"].text() != "observed" ||
        out["role_status"].text() != "observed" ||
        out["cardinality"].text() != requested["cardinality"].text() ||
        out["cardinality_status"].text() != "observed")
      continue;
    if (!selected.null()) return finish("ambiguous");
    selected = member;
  }
  review.set("considered", considered);
  if (selected.null()) return finish("missing_conditional_operation");

  const auto proof = selected["required_argument_proof"];
  const auto restriction = selected["restriction"];
  check(selected["disposition"].text() == "requires_argument_proof" &&
            canonical(proof["argument_index"]) == "0" &&
            proof["input_port"].text() == "strings" &&
            proof["predicate"].text() == ascii_byte_records &&
            proof["scope"].text() == "every_byte_of_every_record" &&
            proof["failure"].text() == "reject_before_consumer" &&
            restriction["domain"].text() == proof["predicate"].text() &&
            canonical(restriction["discharge_required"]) == "true",
        "Conditional argument requirement is unsupported");
  if (!record_guard_facts(task["input"]["record_guard"]).seven_bit)
    return finish("argument_proof_unavailable");
  result.provider = verify_conditional_provider(package, selected, ordinary_rows);
  result.selected = selected;
  review.set("handoff_sha256", authority["handoff_sha256"]);
  review.set("receipt_sha256", handoff["receipt_sha256"]);
  review.set("view_sha256", handoff["conditional_bindings_sha256"]);
  review.set("member", selected["key"]);
  review.set("logical_id", selected["logical_id"]);
  review.set("producer_contract_sha256", selected["producer_contract_sha256"]);
  review.set("binding_sha256", selected["binding_sha256"]);
  review.set("required_argument_proof", proof);
  return finish("requires_emitted_argument_proof");
}

inline Json verified_conditional_flow(const ConditionalRecords &conditional, const Json &task,
                                      const Json &decision, const Json &emitted, const Json &guard) {
  const auto plan = emitted["plan"], steps = plan["steps"], edge = guard["consumers"].at(0);
  const auto binding = conditional.provider.binding;
  const auto predicate = conditional.selected["required_argument_proof"];
  const auto checked_value = required_text(guard, "checked_value");
  check(guard["consumers"].size() == 1 && steps.size() >= 4 &&
            canonical(plan["preprocess"]) == canonical(steps.at(1)) &&
            edge["provider"].text() == binding["id"].text() &&
            canonical(edge["step"]) == "1" &&
            canonical(edge["argument_index"]) == canonical(predicate["argument_index"]) &&
            edge["input_port"].text() == predicate["input_port"].text() &&
            edge["value"].text() == checked_value &&
            guard["predicate"].text() == predicate["predicate"].text() &&
            guard["scope"].text() == predicate["scope"].text() &&
            guard["failure"].text() == predicate["failure"].text() &&
            steps.at(1)["to"].text() == binding["to"].text(),
        "The conditional argument does not receive the checked reader result");
  const auto source = required_text(emitted, "source");
  const auto checked_at = source.find("require_ascii(" + checked_value + ");");
  const auto transformed_at = source.find("const auto transformed = " +
      required_text(binding, "call") + "(" + checked_value + ");");
  check(checked_at != source.npos && transformed_at != source.npos && checked_at < transformed_at,
        "The conditional call is not dominated by the check on its argument");
  auto following = Json::array();
  const auto results = decision["eligible"];
  for (std::size_t slot = 0; slot < results.size(); ++slot) {
    const auto result = results.at(slot);
    const auto call = source.find("const auto result_" + std::to_string(slot) + " = " +
                                  required_text(result, "call") + "(transformed);");
    check(call != source.npos && transformed_at < call &&
              steps.at(slot + 2)["from"].text() == binding["to"].text(),
          "The result call does not receive the transform result");
    following.push(binding_admission::object({
        {"binding", result["id"]}, {"call", result["call"]}, {"argument_index", Json::number(0)},
        {"value", Json::string("transformed")}}));
  }
  const auto writer = decision["output_endpoint_evidence"];
  const auto reader = reported_zip_records(task) ? decision["archive_reader_review"]
                                                 : decision["input_record_claim_evidence"];
  auto proof = binding_admission::object({
      {"schema", Json::string("unllm.conditional-file-argument-proof/1")},
      {"catalog_sha256", decision["package"]}, {"task_sha256", decision["task_sha256"]},
      {"review", decision["conditional_record_review"]},
      {"guard_obligations", task["admission"]["input_record_guard_obligations"]},
      {"reader_endpoint", reader}, {"writer_endpoint", writer},
      {"binding", binding}, {"abi", conditional.selected["abi"]},
      {"implementation", conditional.selected["implementation"]},
      {"required_argument", predicate}, {"guard", guard}, {"actual_argument", edge},
      {"following_calls", following}, {"scope", Json::string("emitted_runtime_check")},
      {"component_sha256", Json::string(sha256(source))}, {"emission_plan_sha256", Json::string(digest(plan))}});
  if (task["operation"].contains(result_record_stream.key)) {
    const auto stream = task["operation"][result_record_stream.key];
    check(stream.text() == transformed_records, "Conditional result must receive the reviewed transformed stream");
    proof.set("result_stream", stream);
    proof.set("result_stream_obligations", task["admission"][result_record_stream.obligations]);
  }
  if (reported_zip_records(task)) {
    const auto capture_at = source.find("const auto " + checked_value + " = " +
        required_text(reader["selected"]["raw"], "call") + "(input_path);");
    check(capture_at != source.npos && capture_at < checked_at,
          "The checked ZIP names do not come from the selected reader call");
    proof.set("pathname_locale", Json::string("C.UTF-8"));
  }
  if (preprocessed_measurement_task(task)) {
    const auto order = decision["output_order_evidence"];
    check(results.size() == 1 && order["binding"].text() == required_text(results.at(0), "id") &&
              order["order"].text() == "input" &&
              source.find(required_text(writer["binding"], "call") +
                          "(output_path, result_0);") != source.npos,
          "The writer does not receive the full reviewed measurement vector");
    proof.set("measurement_evidence", order);
    proof.set("writer_argument", Json::string("result_0"));
  }
  if (aligned_group_task(task)) {
    const auto companion = decision["aligned_values_lookup"]["binding"];
    const auto values_at = source.find("const auto values = " + required_text(companion, "call") +
                                       "(values_path);");
    const auto reduction_at = source.find("return sum_aligned_int64(transformed, values);");
    check(results.size() == 0 && values_at != source.npos && reduction_at != source.npos &&
              transformed_at < values_at && values_at < reduction_at,
          "Group reduction does not receive the transformed keys and verified aligned values");
    proof.set("following_native_reduction", plan["aligned_values"]["projection"]);
  }
  return proof;
}
} // namespace v5
