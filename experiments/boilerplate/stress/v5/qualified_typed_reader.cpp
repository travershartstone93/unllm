#include "qualified_typed_reader.h"
#include "pinned_database.h"

#include <algorithm>
#include <map>

namespace v5 {
namespace {
using binding_admission::Package;
using binding_admission::file_pin;
using binding_admission::object;

constexpr auto typed_view = "unllm.qualified-typed-readers/1";
constexpr auto typed_document = "qualified-typed-readers.json";
constexpr auto typed_index = "qualified-typed-readers.sqlite";

Json reviewed_member(const Package &package, const std::string &prefix, const Json &reference) {
  const auto member = required_text(reference, "path");
  const auto pin = required_text(reference, "sha256");
  const fs::path path(member);
  check(member.starts_with(prefix) && path.lexically_normal() == path &&
            fs::canonical(package.root / path) == package.root / path && package.pin(member) == pin,
        "Qualified typed reader evidence crosses its pinned archive");
  return package.json(member);
}

Json selected_reader(const Package &package, const Json &entry) {
  const auto binding = entry["binding"], scope = entry["scope"];
  const auto binding_pin = required_text(entry, "binding_sha256");
  const auto scope_pin = required_text(entry, "scope_sha256");
  const auto logical = required_text(entry, "logical_id");
  check(binding_pin == digest(binding) && scope_pin == digest(scope) &&
            logical == digest(object({{"binding_sha256", entry["binding_sha256"]},
                                      {"scope_sha256", entry["scope_sha256"]}})) &&
            entry["level"].text() == "ordinary-emission-tested",
        "Qualified typed reader identity differs from its binding or scope");
  const auto prefix = "evidence/typed-readers/" + logical + "/";
  const auto candidate_member = prefix + "candidate/manifest.json";
  check(entry["candidate_manifest"].text() == candidate_member, "Unexpected qualified typed candidate path");
  const auto candidate_pin = required_text(binding, "candidate_sha256");
  const auto candidate = reviewed_member(package, prefix, object({
      {"path", Json::string(candidate_member)}, {"sha256", Json::string(candidate_pin)}}));
  check(candidate["files"].is_object() && candidate["files"].size() <= 64, "Invalid qualified candidate inventory");
  for (const auto &[name, pin] : candidate["files"].members()) {
    const fs::path member(name);
    const auto relative = prefix + "candidate/" + name;
    check(!member.empty() && !member.is_absolute() && member.lexically_normal() == member &&
              *member.begin() != ".." && fs::canonical(package.root / relative) == package.root / relative &&
              package.pin(relative) == pin.text() && file_pin(package.root / relative) == pin.text(),
          "Qualified candidate member differs: " + name);
  }

  const auto qualification = entry["qualification"];
  const auto grant = reviewed_member(package, prefix, qualification["decision"]);
  const auto official = reviewed_member(package, prefix, qualification["official_result"]);
  const auto handoff = reviewed_member(package, prefix, qualification["ordinary_handoff"]);
  check(grant["decision"].text() == "approved" &&
            grant["permission"].text() == "stage_one_prepared_typed_sqlite_reader_in_an_isolated_reviewed_successor" &&
            grant["production_activation"].is_boolean() && !grant["production_activation"].flag() &&
            canonical(grant["intended_scope"]) == canonical(scope) &&
            grant["qualification"]["sha256"].text() == qualification["official_result"]["sha256"].text() &&
            grant["ordinary_handoff"]["sha256"].text() == qualification["ordinary_handoff"]["sha256"].text() &&
            official["schema"].text() == "unllm.evaluator-typed-projection-result/1" &&
            official["status"].text() == "prepared_reader_and_emitted_report_behavior_verified" &&
            official["input_preservation_verified"].is_boolean() && official["input_preservation_verified"].flag() &&
            canonical(official["intended_scope"]) == canonical(scope) &&
            canonical(official["ordinary_handoff"]) == canonical(grant["ordinary_handoff"]) &&
            official["proposal"]["sha256"].text() == grant["proposal_sha256"].text() &&
            canonical(official["program"]) == canonical(handoff["program"]) &&
            canonical(handoff["scope"]) == canonical(scope) &&
            canonical(handoff["selected_declaration"]) == canonical(binding) &&
            handoff["candidate_manifest"]["sha256"].text() == candidate_pin &&
            handoff["gap_id"].text() == candidate["gap_id"].text(),
        "Qualified typed reader decision, scoped behavior or handoff differs");

  const auto jobs = qualification["jobs"], committed = official["jobs"];
  check(jobs.is_array() && jobs.size() == 2 && committed.is_array() && committed.size() == 2,
        "Qualified typed reader needs both committed jobs");
  for (const auto *name : {"standalone_typed_rows", "ordinary_emission_and_exact_removal"}) {
    const bool emission = std::string_view(name) == "ordinary_emission_and_exact_removal";
    const auto row = binding_admission::exact_row(jobs, "name", name);
    const auto job = binding_admission::exact_row(committed, "job", name);
    const auto result = reviewed_member(package, prefix, object({{"path", row["result"]},
                                                                {"sha256", row["result_sha256"]}}));
    const auto checkpoint = reviewed_member(package, prefix, object({{"path", row["checkpoint"]},
                                                                    {"sha256", row["checkpoint_sha256"]}}));
    check(row["result_sha256"].text() == job["result"]["sha256"].text() &&
              row["checkpoint_sha256"].text() == job["checkpoint"]["sha256"].text() &&
              checkpoint["phase"].text() == name && checkpoint["attempt"].integer() == 1 &&
              job["attempts"].integer() == 1 && row["cases"].is_integer() && row["cases"].integer() > 0 &&
              canonical(row["cases"]) == canonical(result["planned_cases"]) &&
              canonical(row["cases"]) == canonical(result["passed"]) &&
              canonical(row["cases"]) == canonical(job["passed"]) &&
              result["disposition"].text() == (emission ? "ordinary-qualified" : "standalone-verified") &&
              result["exact_removal_verified"].is_boolean() &&
              result["exact_removal_verified"].flag() == emission &&
              result["scope_sha256"].text() == official["proposal"]["sha256"].text() &&
              result["runtime_sha256"].text() == binding["sqlite_runtime_sha256"].text() &&
              result["resolved_runtime"][binding["library"].text()]["sha256"].text() ==
                  binding["library_sha256"].text() &&
              result["resolved_runtime"]["runtime/lib/libsqlite3.so.0"]["sha256"].text() ==
                  binding["sqlite_runtime_sha256"].text() &&
              result["program_sha256"].text() == job["program_sha256"].text() &&
              (!emission || result["program_sha256"].text() == official["program"]["sha256"].text()),
          "Qualified typed reader differs from a committed job: " + std::string(name));
  }
  return object({{"record", entry}, {"origin_candidate", handoff["candidate_manifest"]},
                 {"qualified_gap_id", handoff["gap_id"]}});
}
} // namespace

Json lookup_qualified_typed_reader(const Package &package, const Json &task) {
  const auto scope = task["input"][relation_scope];
  const auto view = package.manifest["interfaces"]["qualified_typed_readers"];
  if (view.null() && scope.null()) return {};
  auto evidence = object({{"required_scope", scope}, {"abi", Json::string(prepared_row_abi)},
                          {"matches", Json::array()}});
  if (view.null()) {
    evidence.set("status", Json::string("typed_reader_view_absent"));
    return evidence;
  }
  check(view["version"].text() == typed_view && view["document"].text() == typed_document &&
            view["database"].text() == typed_index && view["table"].text() == "qualified_typed_reader",
        "Unsupported qualified typed-reader projection");
  evidence.set("document_sha256", Json::string(package.pin(typed_document)));
  evidence.set("index_sha256", Json::string(package.pin(typed_index)));
  if (scope.null()) {
    evidence.set("status", Json::string("confirmed_relation_scope_required"));
    return evidence;
  }

  const auto doc = package.json(typed_document);
  const auto records = doc["records"];
  check(doc["schema"].text() == typed_view && records.is_array() && records.size() <= 64,
        "Invalid qualified typed-reader inventory");
  const auto from = "in:" + required_text(task, "input_type");
  const auto to = required_text(task["input"], "port");
  const auto access = required_text(task["input"], "access");
  const PinnedDatabase db(package.root / typed_index, package.pin(typed_index));
  auto query = prepare(db.get(), "SELECT logical_id,binding_sha256,scope_sha256,level FROM qualified_typed_reader "
                                "WHERE from_port=? AND to_port=? AND access=? AND abi=? AND scope_sha256=? "
                                "ORDER BY logical_id LIMIT 65");
  bind_text(query, 1, from);
  bind_text(query, 2, to);
  bind_text(query, 3, access);
  bind_text(query, 4, prepared_row_abi);
  bind_text(query, 5, digest(scope));
  auto indexed = Json::array(), declared = Json::array();
  int step;
  while ((step = sqlite3_step(query.get())) == SQLITE_ROW) {
    auto hit = Json::object();
    int column = 0;
    for (const auto *field : {"logical_id", "binding_sha256", "scope_sha256", "level"}) {
      const auto *value = sqlite3_column_text(query.get(), column++);
      check(value, "Incomplete typed reader index row");
      hit.set(field, Json::string(reinterpret_cast<const char *>(value)));
    }
    indexed.push(hit);
  }
  check(step == SQLITE_DONE && indexed.size() <= 64, "Incomplete or oversized typed reader lookup");
  std::map<std::string, Json> matches;
  for (const auto &entry : records.items()) {
    const auto row = entry["binding"];
    if (row["from"].text() == from && row["to"].text() == to && row["access"].text() == access &&
        row["abi"].text() == prepared_row_abi && canonical(entry["scope"]) == canonical(scope))
      check(matches.emplace(required_text(entry, "logical_id"), entry).second,
            "Duplicate qualified typed reader");
  }
  for (const auto &[id, entry] : matches)
    declared.push(object({{"logical_id", Json::string(id)}, {"binding_sha256", entry["binding_sha256"]},
                          {"scope_sha256", entry["scope_sha256"]}, {"level", entry["level"]}}));
  check(canonical(indexed) == canonical(declared), "Typed reader index differs from its qualified inventory");
  evidence.set("matches", indexed);
  if (matches.empty()) {
    evidence.set("status", Json::string("no_reader_for_confirmed_scope"));
  } else {
    check(matches.size() == 1, "Ambiguous qualified typed reader for the exact input scope");
    evidence.set("selected", selected_reader(package, matches.begin()->second));
    evidence.set("status", Json::string("selected"));
  }
  return evidence;
}

PreparedTypedProjection prepare_qualified_typed_reader(const Package &package, const Json &selection) {
  const auto record = selection["record"];
  PreparedTypedProjection reader;
  reader.decision = Json::object();
  reader.binding = record["binding"];
  reader.candidate_manifest = package.root / required_text(record, "candidate_manifest");
  const auto archived = fs::path(required_text(selection["origin_candidate"], "path"));
  check(archived.is_absolute() && archived.filename() == "manifest.json",
        "Invalid qualified reader build origin");
  verify_typed_projection_material(reader, required_text(reader.binding, "candidate_sha256"),
                                   required_text(selection, "qualified_gap_id"), archived.parent_path());
  reader.decision.set("status", Json::string("selected_qualified_reader"));
  reader.decision.set("qualified_record", record);
  return reader;
}
} // namespace v5
