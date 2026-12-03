#pragma once

#include "qualified_binding_view.h"
#include "reviewed_bulk_frame_union.h"
#include "reviewed_scalar_file_intake.h"

namespace v5 {

inline std::string scalar_witness_input(const Json &test) {
  if (test.contains("bytes_hex")) {
    const auto hex = test["bytes_hex"].text();
    check(hex.size() % 2 == 0, "Invalid checksum witness length");
    std::string bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
      unsigned value{};
      const auto end = hex.data() + i + 2;
      const auto parsed = std::from_chars(end - 2, end, value, 16);
      check(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid checksum witness bytes");
      bytes += static_cast<char>(value);
    }
    return bytes;
  }
  check(test["bytes"].is_string(), "Missing scalar input witness");
  return test["bytes"].text();
}

inline std::string scalar_observed_meaning(const Json &profile, const Json &direct) {
  if (profile["id"].text() == "unicode-binary") {
    const auto property = scalar_meaning(required_text(direct, "canonical_property"));
    check(!property.empty() && direct["scalars"].integer() == 1112064 &&
              property == scalar_meaning(required_text(profile, "meaning")),
          "Unicode property evidence differs from the reviewed scalar domain");
    return property;
  }
  check(profile["id"].text() == "checksum", "Unsupported file-report review profile");
  for (const auto &test : direct["cases"].items()) {
    if (scalar_witness_input(test) != "123456789" || !test["expected"].is_integer()) continue;
    const auto algorithm = profile["meaning"].text();
    const auto standard = std::ranges::find_if(reviewed_checksum_standards, [&](const auto &value) {
      return value.qualification_profile == algorithm && value.check == test["expected"].integer();
    });
    if (standard != reviewed_checksum_standards.end()) return std::string(standard->name);
  }
  throw Unsupported("No independent checksum-standard discriminator");
}

inline void verify_scalar_observations(const Json &direct, const Json &integration, bool checksum) {
  const auto tests = direct["cases"], observations = integration["observations"];
  check(tests.is_array() && observations.is_array() && tests.size() >= 5 && tests.size() == observations.size(),
        "Incomplete scalar standalone and ordinary coverage");
  bool passed = false, refused = false;
  for (std::size_t i = 0; i < tests.size(); ++i) {
    const auto test = tests.at(i), row = observations.at(i), wanted = test["expected"];
    const bool reject = test["refuse"].flag();
    const bool typed = checksum ? wanted.is_integer() && wanted.integer() >= 0 &&
                                      wanted.integer() <= 4294967295LL : wanted.is_boolean();
    check(row["input_sha256"].text() == sha256(scalar_witness_input(test)) &&
              (reject ? row["exit"].integer(-1) == 1 && row["destination_preserved"].flag()
                      : row["exit"].integer(-1) == 0 && typed && canonical(wanted) == canonical(row["value"])),
          "Ordinary scalar result differs from its standalone observation");
    passed |= !reject;
    refused |= reject;
  }
  check(passed && refused, "Scalar qualification must cover success and failure");
}

inline Json resolve_scalar_file(const fs::path &pkg, const std::string &pin, const Json &task) {
  using namespace binding_admission;
  validate_scalar_file(task);
  const Package catalog{pkg, pinned_json(pkg / "manifest.json", pin)};
  const auto &manifest = catalog.manifest;
  auto eligible = Json::array(), considered = Json::array();
  auto result = object({{"schema", Json::string("unllm.scalar-file-decision/1")},
      {"package", Json::string(pin)}, {"task_sha256", Json::string(digest(task))},
      {"input", task["input"]}, {"output", task["output"]}, {"file_report", task["file_report"]}});
  auto status = std::string("no_qualified_provider");
  const auto view = manifest["interfaces"]["bulk_qualification"];
  if (!view.null() || !manifest["interfaces"]["bulk_frame_union"].null()) try {
    constexpr auto path = "evidence/bulk-qualification/return.json";
    constexpr auto schema = "unllm.bulk-qualification-catalog/1";
    check((view.null() || (view["version"].text() == schema && view["record"].text() == path)) &&
          manifest["status"].text() == "local additive staged review",
          "Unsupported scalar qualification catalog interface");
    const auto cohort = catalog.json(path);
    const auto union_review = reviewed_bulk_frame_union(catalog);
    check(cohort["schema"].text() == schema &&
          cohort["production_activation"].is_boolean() && !cohort["production_activation"].flag() &&
          cohort["members"].is_array(), "Invalid scalar qualification cohort");
    check(view.null() ? !union_review.null() &&
                            canonical(cohort["parent"]) == canonical(union_review["live_ancestor"]) &&
                            canonical(cohort["members"]) == canonical(union_review["members"])
                       : cohort["parent"]["sha256"].text() == required_text(view, "parent_sha256") &&
                            cohort["batch"].text() == required_text(view, "batch_sha256"),
          "Scalar qualification cohort differs from its catalog");
    result.set("qualification_sha256", Json::string(catalog.pin(path)));
    const auto input_type = required_text(task, "input_type");
    const auto from = "in:" + input_type;
    const auto type = task["output"]["json_type"].text();
    const bool checksum = task["file_report"]["kind"].text() == "checksum";
    const auto report_meaning = task["file_report"]["meaning"].text();
    verify_bundle(pkg, pin);
    const auto rows = catalog.json("bundle/providers/contracts.json")["providers"];
    PinnedDatabase db(pkg / "contracts.sqlite", catalog.pin("contracts.sqlite"));
    QualifiedBindingView qualified(catalog);
    std::string authority;
    const auto exact = catalog.json("qualified-bindings.json")["records"];
    for (const auto &member : cohort["members"].items()) {
      const auto binding = member["binding"], key = binding["key"];
      if (key["from"].text() != from || key["to"].text() != "out:application/json") continue;
      const auto id = required_text(key, "binding_id");
      const auto hit = qualified.select(db.get(), rows, id, from, "out:application/json",
                                       {"postconditions", "refinements", "effects"});
      check(!hit.null() && canonical(binding) == canonical(hit["record"]) &&
            member["manifest_sha256"].text() == hit["manifest_sha256"].text() &&
            std::ranges::any_of(exact.items(), [&](const Json &entry) {
              return canonical(entry) == canonical(member);
            }), "Scalar cohort member has no exact qualified binding: " + id);
      const auto dir = "evidence/retained-bindings/" + required_text(binding, "logical_id") + "/";
      const auto contract = catalog.json(dir + "contract.json");
      const auto scope = catalog.json(dir + "scope.json");
      const auto direct = catalog.json(dir + "standalone.json");
      const auto integration = catalog.json(dir + "integration.json");
      const auto profile = scope["candidate"]["profile"];
      const auto family = required_text(scope["candidate"], "family");
      const auto admitted_authority = required_text(scope, "authority");
      check(admitted_authority.size() == 64 && admitted_authority.find_first_not_of("0123456789abcdef") == admitted_authority.npos &&
            (authority.empty() || authority == admitted_authority), "Mixed scalar qualification authority");
      authority = admitted_authority;
      check(scope["candidate"]["operation"].text() == id && profile["from"].text() == input_type &&
            scope["batch"].text() == cohort["batch"].text() &&
            family == contract["source"]["id"].text() &&
            contract["qualification"]["independent"].text() == "standalone.json" &&
            contract["qualification"]["integration"].text() == "integration.json" &&
            direct["candidate_executed"].flag() && direct["exit"].integer(-1) == 0 &&
            direct["behavior_sha256"].text() == contract["fingerprint"]["observations_sha256"].text() &&
            canonical(integration["row"]) == canonical(hit["raw"]) &&
            integration["header_sha256"].text() == binding["header_sha256"].text() &&
            integration["ordinary_complete"].integer(-1) == 1 &&
            integration["exact_removal_complete"].integer(-1) == 0,
            "Scalar behavior evidence crossed its approved binding or batch: " + id);
      const auto observed = scalar_observed_meaning(profile, direct);
      const bool candidate_checksum = profile["id"].text() == "checksum";
      const std::string observed_type = candidate_checksum ? "uint32" : "boolean";
      verify_scalar_observations(direct, integration, candidate_checksum);
      auto entry = object({{"binding", binding}, {"domain", Json::string(candidate_checksum ? "raw_bytes" : "json_unicode_scalar")},
          {"meaning", Json::string(observed)}, {"json_type", Json::string(observed_type)},
          {"standalone_sha256", Json::string(catalog.pin(dir + "standalone.json"))},
          {"integration_sha256", Json::string(catalog.pin(dir + "integration.json"))},
          {"scope_sha256", Json::string(catalog.pin(dir + "scope.json"))}});
      const bool matches = candidate_checksum == checksum && observed == report_meaning && observed_type == type;
      entry.set("matches", Json::boolean(matches));
      considered.push(entry);
      if (!matches) continue;
      const auto environment = catalog.json(dir + "environment.json");
      const auto runtime = environment["runtime"][family];
      const fs::path runtime_path = required_text(runtime, "path");
      check(runtime_path.parent_path() == "/usr/lib" && runtime_path == profile["library"].text() &&
            file_pin(runtime_path) == required_text(runtime, "sha256"),
            "Scalar runtime differs from the reviewed file-report binding");
      auto selected = hit;
      selected.set("evidence", entry);
      selected.set("runtime", runtime);
      eligible.push(selected);
    }
    if (eligible.size() == 1) status = "selected";
    if (eligible.size() > 1) status = "ambiguous";
  } catch (const std::exception &e) {
    eligible = Json::array();
    status = "missing_evidence";
    result.set("diagnostic", Json::string(e.what()));
  }
  if (status == "no_qualified_provider")
    result.set("diagnostic", Json::string("No reviewed binding matches this input domain, operation and JSON result type."));
  if (status == "ambiguous")
    result.set("diagnostic", Json::string("More than one reviewed binding matches this operation and typed domain."));
  result.set("status", Json::string(status));
  result.set("considered", considered);
  result.set("eligible", eligible);
  return result;
}

inline constexpr char scalar_file_driver[] = R"cpp(#include "component.hpp"
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <charconv>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    std::signal(SIGXFSZ, SIG_IGN);
    try {
        namespace fs = std::filesystem;
        const fs::path input_path(argv[1]), destination(argv[2]);
        const auto previous = fs::symlink_status(destination);
        if (!fs::is_regular_file(input_path) ||
            (fs::exists(previous) && (!fs::is_regular_file(previous) ||
             fs::equivalent(input_path, destination) || ::access(destination.c_str(), W_OK) != 0))) return 1;
        QFile input(QFile::decodeName(argv[1]));
        if (!input.open(QIODevice::ReadOnly)) return 1;
        const auto bytes = input.read(UNLLM_SCALAR_MAX_BYTES + 1);
        if (bytes.size() > UNLLM_SCALAR_MAX_BYTES || input.error() != QFile::NoError || !input.atEnd()) return 1;

        QTemporaryDir work;
        if (!work.isValid()) return 1;
        QFile snapshot(work.filePath("input"));
        if (!snapshot.open(QIODevice::WriteOnly) || snapshot.write(bytes) != bytes.size() ||
            !snapshot.flush()) return 1;
        snapshot.close();
        const auto in = QFile::encodeName(snapshot.fileName());
        const auto out = QFile::encodeName(work.filePath("output"));
        component_0(in.constData(), out.constData());

        QFile result(QFile::decodeName(out));
        if (!result.open(QIODevice::ReadOnly)) return 1;
        const auto encoded = result.read(65);
        if (encoded.size() > 64 || result.error() != QFile::NoError || !result.atEnd()) return 1;
        const std::string_view json(encoded.constData(), encoded.size());
        const auto begin = json.find_first_not_of(" \t\n\r");
        if (begin == json.npos) return 1;
        const auto value = json.substr(begin, json.find_last_not_of(" \t\n\r") - begin + 1);
#ifdef UNLLM_SCALAR_BOOLEAN
        if (value != "true" && value != "false") return 1;
#else
        if (value.front() < '0' || value.front() > '9' ||
            (value.size() > 1 && value.front() == '0')) return 1;
        std::uint32_t checksum{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), checksum);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) return 1;
#endif
        QSaveFile output(QFile::decodeName(argv[2]));
        if (!output.open(QIODevice::WriteOnly) || output.write(encoded) != encoded.size() ||
            !output.commit()) return 1;
        return 0;
    } catch (...) {
        return 1;
    }
}
)cpp";

inline void build_scalar_file(const fs::path &pkg, const fs::path &dir,
                              const Json &task, const Json &decision) {
  check(decision["status"].text() == "selected" && decision["eligible"].size() == 1,
        "Scalar emission requires one qualified file-report binding");
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto row = decision["eligible"].at(0)["raw"];
  auto rows = Json::array();
  rows.push(row);
  const auto effect = row["effect"].text(required_text(row, "id"));
  const auto requirement = binding_admission::object({{"outcome", Json::string(effect)},
      {"parameters", Json::object()}, {"uncovered", Json::array()}});
  const auto plan = emit_requirements(pkg / "bundle", bin, dir,
      required_text(task, "input_type"), required_text(task, "output_type"),
      requirement, rows, {}, {}, false, false)["providers"].at(0);
  const auto steps = plan["plan"]["steps"];
  check(plan["status"].text() == "complete" && plan["uncovered"].is_array() &&
        plan["uncovered"].size() == 0 && steps.size() == 1 &&
        steps.at(0)["provider"].text() == row["id"].text() &&
        steps.at(0)["from"].text() == row["from"].text() &&
        steps.at(0)["to"].text() == row["to"].text(),
        "Scalar file plan differs from the selected binding");
  Args options{"-DUNLLM_SCALAR_MAX_BYTES=" + task["input"]["max_bytes"].dump()};
  if (task["output"]["json_type"].text() == "boolean") options.push_back("-DUNLLM_SCALAR_BOOLEAN");
  compile(pkg / "bundle", dir, plan, scalar_file_driver, {"Qt6Core"}, options);
}

} // namespace v5
