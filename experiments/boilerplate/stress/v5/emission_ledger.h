#pragma once
#include "assembly_emit.h"
#include <optional>

namespace v5 {
inline BoundParameterPolicy bound_parameter_policy(const Json &rules) {
  fields_only(rules, {"schema", "revision", "bound_parameter_fields"});
  check(rules["schema"].text() == "unllm.typed-emission-rules/1" &&
            rules["revision"].is_integer(),
        "Unsupported emission rule profile");
  const auto version = rules["revision"].integer();
  const auto fields = required_text(rules, "bound_parameter_fields");
  if (version == 1 && fields == "allow_annotations")
    return BoundParameterPolicy::allow_annotations;
  if (version == 2 && fields == "exact_fields")
    return BoundParameterPolicy::exact_fields;
  throw Unsupported("Unsupported emission rule profile");
}

struct PriorEmission {
  fs::path dir;
  std::string ledger_sha256;
};

struct EmissionRun {
  Json rules;
  std::string emitter_sha256;
  PriorEmission prior;
};

inline std::optional<Args> verified_emission(const PriorEmission &prior,
                                             const Args &files,
                                             const Json &inputs,
                                             std::string &reason) {
  if (prior.dir.empty()) {
    reason = "cold";
    return std::nullopt;
  }
  const auto file = prior.dir / "emission-ledger.json";
  if (!fs::is_regular_file(file)) {
    reason = "ledger_missing";
    return std::nullopt;
  }
  const auto bytes = read_file(file);
  if (sha256(bytes) != prior.ledger_sha256) {
    reason = "ledger_digest_mismatch";
    return std::nullopt;
  }
  const auto ledger = Json::parse(bytes);
  if (ledger["schema"].text() != "unllm.emission-ledger/1" ||
      ledger["inputs_sha256"].text() != digest(inputs) ||
      canonical(ledger["inputs"]) != canonical(inputs)) {
    reason = "inputs_changed";
    return std::nullopt;
  }
  const auto outputs = ledger["outputs"];
  Args contents;
  for (const auto &name : files) {
    const auto path = prior.dir / name;
    if (!fs::is_regular_file(path)) {
      reason = "output_missing";
      return std::nullopt;
    }
    auto text = read_file(path);
    if (outputs[name].text() != sha256(text)) {
      reason = "output_digest_mismatch";
      return std::nullopt;
    }
    contents.push_back(std::move(text));
  }
  reason = "verified_inputs_and_outputs";
  return contents;
}

inline Json materialize_emission(const fs::path &dir,
                                 const std::vector<AssemblyStep> &steps,
                                 const Json &inputs,
                                 const PriorEmission &prior) {
  Args files{"app.cpp", "steps.hpp", "source-map.json"};
  for (std::size_t i = 0; i < steps.size(); ++i)
    files.push_back("step_" + std::to_string(i) + ".cpp");
  std::string reason;
  const auto cached = verified_emission(prior, files, inputs, reason);
  Json sources;
  if (cached) {
    for (std::size_t i = 0; i < files.size(); ++i)
      save(dir / files[i], cached->at(i));
    sources = Json::parse(read_file(dir / "source-map.json"));
  } else {
    sources = emit_assembly(dir, steps);
    save(dir / "source-map.json", canonical(sources));
  }
  auto outputs = Json::object();
  for (const auto &name : files)
    outputs.set(name, Json::string(sha256(read_file(dir / name))));
  auto ledger = Json::object();
  ledger.set("schema", Json::string("unllm.emission-ledger/1"));
  ledger.set("inputs", inputs);
  ledger.set("inputs_sha256", Json::string(digest(inputs)));
  ledger.set("outputs", outputs);
  save(dir / "emission-ledger.json", canonical(ledger));
  auto action = Json::object();
  action.set("action", Json::string(cached ? "reused" : "emitted"));
  action.set("reason", Json::string(reason));
  save(dir / "emission-action.json", canonical(action));
  return sources;
}
} // namespace v5
