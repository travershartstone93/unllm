#pragma once
#include "qualified_binding_view.h"
#include "relational_report.h"
#include "relational_runtime.h"
#include "reviewed_file_endpoints.h"

#include <array>

namespace v5 {
inline Json lookup_lf_row_pipeline(const binding_admission::Package &package, const Json &task,
                                   const Json &profile, Json decision) {
  using namespace binding_admission;
  const auto input = "in:" + required_text(task, "input_type");
  const auto port = required_text(task["input"], "port");
  const auto output = "out:" + required_text(task, "output_type");
  const auto projection_pin = package.pin("contracts.sqlite");
  PinnedDatabase db(package.root / "contracts.sqlite", projection_pin);
  const QualifiedBindingView qualified(package);
  const std::array<std::pair<std::string, std::string>, 4> edges{{
      {input, port}, {port, "rows"}, {"rows", "rows"}, {"rows", output}}};
  auto searches = Json::array();
  bool complete = true;
  for (const auto &[from, to] : edges) {
    const auto matches = qualified.edge(db.get(), from, to);
    complete &= matches.size() <= 64;
    searches.push(object({{"from", Json::string(from)}, {"to", Json::string(to)},
                          {"qualified_matches", matches}}));
  }
  decision.set("search_complete", Json::boolean(complete));
  decision.set("qualified_port_searches", searches);
  decision.set("catalog_projection_sha256", Json::string(projection_pin));
  if (!profile.is_object()) {
    decision.set("status", Json::string("missing_evidence"));
    decision.set("input_record_diagnostic", Json::string("LF rows require a pinned reader review"));
    return decision;
  }
  const auto providers = package.json("bundle/providers/contracts.json")["providers"];
  try {
    const auto reader = reviewed_lf_file_reader(package, providers, task, profile);
    const auto connector = input_connector(providers, task);
    decision.set("input_record_claim_evidence", reader);
    auto choices = decision["eligible"];
    choices.push(connector);
  } catch (const std::exception &error) {
    decision.set("status", Json::string("missing_evidence"));
    decision.set("input_record_diagnostic", Json::string(error.what()));
    return decision;
  }
  const auto lowered = row_pipeline::lower(task);
  decision.set("native_row_pipeline", object({{"source", task["operation"]["source"]},
                                              {"stages", lowered.stages},
                                              {"format", task["operation"]["format"]}}));
  decision.set("status", Json::string("selected"));
  // Scope is the four structural edges above. Selection of the LF connector
  // comes from the separate endpoint review, never from a compatibility hit.
  return decision;
}

inline Json emit_lf_row_pipeline(const Json &task, const Json &decision, const fs::path &dir) {
  using namespace binding_admission;
  const auto reader = decision["eligible"].at(0);
  const auto proof = decision["input_record_claim_evidence"];
  const auto header = required_text(reader, "header"), call = required_text(reader, "call");
  check(reader["id"].text() == proof["connector"].text() &&
            digest(reader) == proof["binding"]["binding_sha256"].text() &&
            !reader["destination_first"].flag() && reader["args"].size() == 0 &&
            fs::path(header).filename() == header &&
            header.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == header.npos &&
            call.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:") == call.npos,
        "Row plan has an invalid reviewed reader ABI");
  const auto lowered = row_pipeline::lower(task);
  const auto native = decision["native_row_pipeline"];
  auto steps = Json::array(), headers = Json::array(), bricks = Json::array();
  steps.push(object({{"from", reader["from"]}, {"to", reader["to"]}, {"provider", reader["id"]},
                     {"binding_sha256", Json::string(digest(reader))}}));
  steps.push(object({{"from", reader["to"]}, {"to", Json::string("rows")},
                     {"implementation", Json::string("native_delimited_rows")}, {"source", native["source"]}}));
  for (const auto &stage : lowered.stages.items())
    steps.push(object({{"from", Json::string("rows")}, {"to", Json::string("rows")},
                       {"implementation", Json::string("native_row_stage")}, {"stage", stage}}));
  steps.push(object({{"from", Json::string("rows")},
                     {"to", Json::string("out:" + required_text(task, "output_type"))},
                     {"implementation", Json::string("native_ascii_tsv")}, {"format", native["format"]}}));
  headers.push(reader["header"]);
  bricks.push(reader["brick"]);
  std::ostringstream source;
  source << "#pragma once\n#include \"" << header << "\"\n" << relational_runtime
         << "\ninline void component_0(const char* input_path, const char* output_path) {\n"
         << "  using namespace row_report;\n  const auto lines = " << call << "(input_path);\n"
         << lowered.input << lowered.rows << lowered.output << "}\n";
  auto plan = object({{"status", Json::string("complete")}, {"bricks", bricks}, {"headers", headers},
                      {"source", Json::string(source.str())},
                      {"typed_gaps", Json::array()}, {"uncovered", Json::array()},
                      {"plan", object({{"status", Json::string("complete")},
                                       {"kind", Json::string("native_row_pipeline")}, {"steps", steps}})}});
  auto providers = Json::array();
  providers.push(plan);
  save(dir / "emission.json", canonical(object({{"providers", providers}})));
  return plan;
}
} // namespace v5
