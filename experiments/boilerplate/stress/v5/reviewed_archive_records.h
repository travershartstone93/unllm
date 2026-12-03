#pragma once

#include "qualified_binding_view.h"
#include "record_file_goal.h"

namespace v5 {
inline Json reviewed_zip_records(const binding_admission::Package &package, sqlite3 *db,
                                 const Json &rows, const Json &task) {
  using binding_admission::object;
  using binding_admission::exact_row;
  const auto layout = package.manifest["status"].text();
  check(layout == "local staged review" || layout == "local additive staged review",
        "Archive record selection requires a reviewed catalog layout");
  const auto mime = "in:" + required_text(task, "input_type");
  const auto port = required_text(task["input"], "port");
  const auto member_selection = task["input"][archive_member_selection];
  const binding_admission::QualifiedBindingView qualified(package);

  auto considered = Json::array();
  Json selected;
  auto status = std::string("missing_qualified_archive_reader");
  for (const auto &raw : rows.items()) {
    if (raw["from"].text() != mime || raw["to"].text() != port ||
        raw["effect"].null() || !raw["args"].is_array() || raw["args"].size()) continue;
    auto entry = object({{"binding", raw["id"]}, {"provider", raw["brick"]}});
    const auto match = qualified.select(db, rows, required_text(raw, "id"), mime, port, {"postconditions"});
    if (match.null()) {
      entry.set("status", Json::string("not_qualified"));
      considered.push(entry);
      continue;
    }
    const auto record = match["record"];
    entry.set("qualified_binding", record);
    const auto prefix = "evidence/retained-bindings/" + required_text(record, "logical_id") + "/";
    const auto spec = package.json(prefix + "spec.json");
    const auto observed = package.json(prefix + "standalone.json");
    const auto invariant = [&](const char *name) {
      const auto example = exact_row(spec["cases"], "name", name);
      const auto verdict = exact_row(observed["cases"], "case", name);
      return example["expected"].is_array() && verdict["exit"].is_integer() &&
             verdict["exit"].integer() == 0 && canonical(example["expected"]) == canonical(verdict["names"]);
    };
    check(canonical(spec["binding"]) == canonical(record["key"]),
          "Archive observations refer to a different qualified binding");
    const auto rejects = [&](const char *name) {
      const auto trial = exact_row(observed["cases"], "case", name);
      return trial["exit"].is_integer() && trial["exit"].integer() != 0 && trial["names"].null();
    };
    if (!invariant("archive-order") || !invariant("only-nonregular") || !invariant("empty-zip") ||
        !rejects("unrecognized-input") || !rejects("missing-input")) {
      entry.set("status", Json::string("member_filter_mismatch"));
      considered.push(entry);
      continue;
    }
    const auto contract = package.json(prefix + "contract.json");
    const auto documented = required_text(contract["interface"], "semantic_output");
    const auto integration = package.json(prefix + "integration.json");
    check(integration["chain"].size() > 1 && integration["chain"].at(0).text() == raw["id"].text(),
          "Ordinary archive observations refer to a different reader");
    for (const auto *name : {"archive-order", "only-nonregular", "empty-zip",
                             "stored-backslash", "stored-forward-slash"}) {
      const auto actual = exact_row(observed["cases"], "case", name);
      std::set<std::string> destinations;
      for (const auto &test : integration["staged"]["cases"].items()) {
        if (test["case"].text() != name) continue;
        check(test["exit"].is_integer() && test["exit"].integer() == 0 &&
                  canonical(test["names"]) == canonical(actual["names"]) &&
                  required_text(test, "input_sha256") == required_text(actual, "input_sha256") &&
                  destinations.insert(required_text(test, "destination_before")).second,
              "Ordinary ZIP witness differs from the direct observation");
      }
      check(destinations == std::set<std::string>{"absent", "existing"},
            "ZIP witness lacks an ordinary destination control");
    }
    if (documented != "Ordered regular-member pathnames as reported by libarchive. Distinct stored spellings can produce identical reported names.") {
      entry.set("status", Json::string("pathname_representation_unverified"));
      considered.push(entry);
      continue;
    }
    const auto environment = package.json(prefix + "environment.json");
    auto runtime_directory = run({"pkg-config", "--variable=libdir", "libarchive"});
    if (runtime_directory.ends_with('\n')) runtime_directory.pop_back();
    const auto runtime = fs::canonical(fs::path(runtime_directory) / "libarchive.so");
    const auto runtime_pin = required_text(environment, "linked_libarchive_sha256");
    check(run({"pkg-config", "--modversion", "libarchive"}) == required_text(environment, "libarchive_version") &&
              binding_admission::file_pin(runtime) == runtime_pin,
          "Archive reader runtime differs from the qualified observations");

    const auto spellings = package.json(prefix + "archive-spelling.json")["cases"];
    const auto spelling_observations = package.json(prefix + "spelling-observations.json");
    const auto distinct_a = exact_row(spellings, "name", "stored-backslash");
    const auto distinct_b = exact_row(spellings, "name", "stored-forward-slash");
    check(invariant("stored-backslash") && invariant("stored-forward-slash") &&
              required_text(distinct_a, "stored_name_hex") != required_text(distinct_b, "stored_name_hex") &&
              canonical(distinct_a["expected"]) == canonical(distinct_b["expected"]),
          "Archive spelling proof lacks the reviewed collision");
    for (const auto &sample : {distinct_a, distinct_b}) {
      const auto name = required_text(sample, "name");
      const auto literal = spelling_observations[name];
      const auto direct = exact_row(observed["cases"], "case", name);
      check(required_text(literal, "central_name_hex") == required_text(sample, "stored_name_hex") &&
                required_text(literal, "input_sha256") == required_text(sample, "input_sha256") &&
                required_text(direct, "input_sha256") == required_text(sample, "input_sha256") &&
                canonical(direct["names"]) == canonical(sample["expected"]),
            "The reported and stored archive spelling observations do not describe the same input");
    }
    entry.set("pathname_representation", Json::string("reported"));
    entry.set("runtime_sha256", Json::string(runtime_pin));
    entry.set("runtime_path", Json::string(runtime.string()));
    auto evidence = Json::object();
    for (const auto *file : {"standalone.json", "integration.json", "spec.json",
                              "environment.json", "archive-spelling.json", "spelling-observations.json"})
      evidence.set(prefix + file, Json::string(package.pin(prefix + file)));
    entry.set("evidence", evidence);
    auto stored = Json::array();
    stored.push(distinct_a["stored_name_hex"]);
    stored.push(distinct_b["stored_name_hex"]);
    entry.set("spelling_collision", object({{"stored_names_hex", stored},
                                             {"reported_names", distinct_a["expected"]}}));
    if (member_selection["pathname_bytes"].text() == "stored") {
      status = "stored_pathname_spelling_unavailable";
      entry.set("status", Json::string("pathname_representation_mismatch"));
    } else {
      check(selected.null(), "Ambiguous qualified archive member reader");
      selected = match;
      selected.set("runtime", object({{"path", entry["runtime_path"]}, {"sha256", entry["runtime_sha256"]}}));
      status = "verified";
      entry.set("status", Json::string("verified"));
    }
    considered.push(entry);
  }
  return object({{"status", Json::string(status)}, {"member_selection", member_selection},
                 {"considered", considered}, {"selected", selected}});
}
} // namespace v5
