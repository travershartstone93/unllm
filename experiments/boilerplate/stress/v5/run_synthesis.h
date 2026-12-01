#pragma once

#include "file_input_evidence.h"
#include "search.h"
#include <sstream>

namespace v5 {
inline Json synthesize_file_run_step(const Json &requirement) {
  const auto predicate = requirement["operation"]["predicate"];
  constexpr auto visits = 6;
  constexpr auto wall_ms = 1000;
  auto answer = unllm::algorithm::synthesize_run_step_bounded(
      required_text(predicate, "comparison"), required_text(predicate, "threshold_int64"),
      visits, after_ms(wall_ms));
  auto budget = Json::object();
  budget.set("candidate_visits", Json::number(visits));
  budget.set("wall_ms", Json::number(wall_ms));
  budget.set("supplied_examples", Json::number(0));
  answer.set("budget", budget);
  return answer;
}

// The host drives one bounded IR step per item and one terminal step.
// Run semantics live in the IR. No whole-sequence argument enters the IR.
inline constexpr char scalar_state_adapter[] = R"cpp(
static Seq apply_scalar_state(const Seq &input) {
  Seq output;
  I state = 0;
  const auto advance = [&](I element, bool terminal) {
    const auto step = algorithm(state, element, terminal);
    if (step.empty() || step.size() > 2 || step.front() < 0)
      throw std::runtime_error("Invalid scalar-state transition");
    state = step.front();
    if (step.size() == 2) output.push_back(step.back());
  };
  for (const I element : input) advance(element, false);
  advance(0, true);
  return output;
}
)cpp";

inline Json emit_synthesized_run(const Json &rows, const Json &task,
                                 const Json &decision, const fs::path &dir) {
  const auto synthesis = decision["native_synthesis"], ir = synthesis["ir"];
  check(synthesis["status"].text() == "candidate" &&
            synthesis["ir_sha256"].text() == digest(ir),
        "Synthesized file step differs from its typed IR");
  const auto program = unllm::algorithm::decode(ir);
  const auto &entry = program.functions.back();
  using unllm::algorithm::Type;
  check(entry.parameters == 3 && entry.slots.at(0) == Type::integer &&
            entry.slots.at(1) == Type::integer && entry.slots.at(2) == Type::boolean &&
            entry.result == Type::sequence, "Synthesized state step has the wrong ABI");
  const auto reader = input_connector(rows, task);
  check(reader["id"].text() == decision["input_domain_evidence"]["connector"].text() &&
            !reader["destination_first"].flag(),
        "Synthesized file plan differs from the verified reader");
  Json writer;
  for (const auto &row : rows.items()) {
    if (!row["effect"].null() || row["from"].text() != task["output"]["port"].text() ||
        row["to"].text() != "out:" + required_text(task, "output_type")) continue;
    check(writer.null(), "Synthesized file plan needs a unique output connector");
    writer = row;
  }
  check(!writer.null(), "Synthesized file plan has no output connector");

  auto steps = Json::array(), bricks = Json::array(), headers = Json::array();
  std::ostringstream source;
  source << "#pragma once\n";
  const auto endpoint = [&](const Json &row) {
    const auto header = required_text(row, "header");
    const auto call = required_text(row, "call");
    check(fs::path(header).filename() == header &&
              header.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == header.npos &&
              call.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:") == call.npos &&
              (!row.contains("args") || (row["args"].is_array() && !row["args"].size())),
          "Unsupported synthesized file endpoint ABI");
    source << "#include \"" << header << "\"\n";
    headers.push(row["header"]);
    bricks.push(row["brick"]);
    auto step = Json::object();
    step.set("from", row["from"]);
    step.set("to", row["to"]);
    step.set("provider", row["id"]);
    return step;
  };
  steps.push(endpoint(reader));
  auto generated = Json::object();
  generated.set("from", task["input"]["port"]);
  generated.set("to", task["output"]["port"]);
  generated.set("implementation", Json::string("native_synthesis"));
  generated.set("ir_sha256", synthesis["ir_sha256"]);
  steps.push(generated);
  steps.push(endpoint(writer));

  source << unllm::algorithm::emit(program, false) << scalar_state_adapter
         << "inline void component_0(const char* input_path, const char* output_path) {\n"
         << "    const auto input = " << required_text(reader, "call") << "(input_path);\n"
         << "    const auto result = apply_scalar_state(input);\n"
         << "    " << required_text(writer, "call") << "("
         << (writer["destination_first"].flag() ? "output_path, result" : "result, output_path")
         << ");\n}\n";
  auto plan = Json::object(), chain = Json::object();
  chain.set("status", Json::string("complete"));
  chain.set("steps", steps);
  plan.set("status", Json::string("complete"));
  plan.set("source", Json::string(source.str()));
  plan.set("bricks", bricks);
  plan.set("headers", headers);
  plan.set("plan", chain);
  plan.set("typed_gaps", Json::array());
  plan.set("uncovered", Json::array());
  plan.set("native_synthesis", synthesis);
  auto emission = Json::object(), providers = Json::array();
  providers.push(plan);
  emission.set("providers", providers);
  save(dir / "emission.json", canonical(emission));
  return plan;
}
} // namespace v5
