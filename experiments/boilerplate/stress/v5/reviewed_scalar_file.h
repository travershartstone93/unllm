#pragma once

#include "qualified_binding_view.h"
#include "reviewed_bulk_frame_union.h"
#include "reviewed_scalar_file_intake.h"
#include <iomanip>
#include <sstream>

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
  auto field_results = Json::array();
  const auto fields = requested_file_fields(task).items();
  std::vector<Json> matches;
  for (std::size_t i = 0; i < fields.size(); ++i) matches.push_back(Json::array());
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
      std::vector<std::size_t> assignments;
      for (std::size_t i = 0; i < fields.size(); ++i)
        if (fields[i]["meaning"].text() == observed && fields[i]["json_type"].text() == observed_type)
          assignments.push_back(i);
      entry.set("matches", Json::boolean(!assignments.empty()));
      considered.push(entry);
      if (assignments.empty()) continue;
      const auto environment = catalog.json(dir + "environment.json");
      const auto runtime = environment["runtime"][family];
      const fs::path runtime_path = required_text(runtime, "path");
      check(runtime_path.parent_path() == "/usr/lib" && runtime_path == profile["library"].text() &&
            file_pin(runtime_path) == required_text(runtime, "sha256"),
            "Scalar runtime differs from the reviewed file-report binding");
      auto selected = hit;
      selected.set("evidence", entry);
      selected.set("runtime", runtime);
      for (const auto i : assignments) matches[i].push(selected);
    }
  } catch (const std::exception &e) {
    status = "missing_evidence";
    result.set("diagnostic", Json::string(e.what()));
  }
  if (status != "missing_evidence") {
    bool missing = false, ambiguous = false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
      missing |= matches[i].size() == 0;
      ambiguous |= matches[i].size() > 1;
      if (named_file_report(task)) {
        const auto count = matches[i].size();
        field_results.push(object({{"field", fields[i]}, {"matches", matches[i]},
            {"status", Json::string(count == 1 ? "selected" : count == 0 ? "no_qualified_provider" : "ambiguous")}}));
        if (count == 1) {
          auto selection = matches[i].at(0).clone();
          selection.set("field", fields[i]);
          eligible.push(selection);
        }
      }
    }
    status = missing ? "no_qualified_provider" : ambiguous ? "ambiguous" : "selected";
    if (!named_file_report(task)) eligible = matches.front();
    else if (status != "selected") eligible = Json::array();
  }
  if (named_file_report(task)) result.set("field_results", field_results);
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
#include <stdexcept>
#include <string_view>
#include <unistd.h>

namespace {
QByteArray checked_value(const QString &path, bool boolean) {
    QFile result(path);
    if (!result.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing report result");
    const auto encoded = result.read(65);
    if (encoded.size() > 64 || result.error() != QFile::NoError || !result.atEnd())
        throw std::runtime_error("Invalid report result size");
    const std::string_view json(encoded.constData(), encoded.size());
    const auto begin = json.find_first_not_of(" \t\n\r");
    if (begin == json.npos) throw std::runtime_error("Missing JSON scalar");
    const auto value = json.substr(begin, json.find_last_not_of(" \t\n\r") - begin + 1);
    if (boolean) {
        if (value != "true" && value != "false") throw std::runtime_error("Expected a JSON boolean");
    } else {
        std::uint32_t count{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
        if (value.front() < '0' || value.front() > '9' || (value.size() > 1 && value.front() == '0') ||
            parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            throw std::runtime_error("Expected an unsigned JSON integer");
    }
    return encoded;
}
}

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
        QByteArray encoded;
#ifdef UNLLM_NAMED_FILE_REPORT
        if (!snapshot.setPermissions(QFileDevice::ReadOwner)) return 1;
        encoded = "{";
        int index = 0;
        for (const auto &field : report_fields) {
            const auto path = work.filePath(QString::number(index));
            const auto out = QFile::encodeName(path);
            field.read(in.constData(), out.constData());
            const auto value = checked_value(path, field.boolean).trimmed();
            if (index++) encoded += ',';
            encoded += field.json_name;
            encoded += ':';
            encoded += value;
        }
        encoded += "}\n";
#else
        const auto path = work.filePath("output");
        const auto out = QFile::encodeName(path);
        component_0(in.constData(), out.constData());
#ifdef UNLLM_SCALAR_BOOLEAN
        encoded = checked_value(path, true);
#else
        encoded = checked_value(path, false);
#endif
#endif
        QSaveFile output(QFile::decodeName(argv[2]));
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly) || output.write(encoded) != encoded.size() ||
            !output.commit()) return 1;
        return 0;
    } catch (...) {
        return 1;
    }
}
)cpp";

inline Json emit_scalar_field(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
                              const Json &task, const Json &row) {
  auto rows = Json::array();
  rows.push(row);
  const auto effect = row["effect"].text(required_text(row, "id"));
  const auto requirement = binding_admission::object({{"outcome", Json::string(effect)},
      {"parameters", Json::object()}, {"uncovered", Json::array()}});
  const auto plan = emit_requirements(bundle, bin, dir, required_text(task, "input_type"),
                                     required_text(task, "output_type"), requirement,
                                     rows, {}, {}, false, false)["providers"].at(0);
  const auto steps = plan["plan"]["steps"];
  check(plan["status"].text() == "complete" && plan["uncovered"].is_array() &&
        plan["uncovered"].size() == 0 && steps.size() == 1 &&
        steps.at(0)["provider"].text() == row["id"].text() &&
        steps.at(0)["from"].text() == row["from"].text() &&
        steps.at(0)["to"].text() == row["to"].text(),
        "Scalar file plan differs from the selected binding");
  return plan;
}

inline void build_named_file_report(const fs::path &bundle, const fs::path &bin, const fs::path &dir,
                                   const Json &task, const Json &decision, Args options) {
  using binding_admission::object;
  auto fields = Json::array(), bricks = Json::array();
  std::ostringstream header, initializers;
  header << "struct ReportField { const char *json_name; bool boolean; "
         << "void (*read)(const char *, const char *); };\n";
  options.push_back("-DUNLLM_NAMED_FILE_REPORT");
  const auto selected = decision["eligible"];
  for (std::size_t i = 0; i < selected.size(); ++i) {
    const auto slot = selected.at(i), field = task["file_report"]["fields"].at(i);
    check(canonical(slot["field"]) == canonical(field), "File report field differs from its selection");
    const auto row = slot["raw"];
    const auto identifier = std::to_string(i);
    const auto field_dir = dir / ("field-" + identifier);
    fs::create_directory(field_dir);
    const auto plan = emit_scalar_field(bundle, bin, field_dir, task, row);
    const auto name = "read_report_field_" + identifier;
    auto source = required_text(plan, "source");
    constexpr std::string_view function = "inline void component_0";
    const auto entry = source.find(std::string(function) + '(');
    check(entry != source.npos, "Ordinary component entry missing");
    source.replace(entry, function.size(), "void " + name);
    const auto file = name + ".cpp";
    save(dir / file, source);
    options.push_back(file);
    bricks.push(row["brick"]);
    header << "void " << name << "(const char *, const char *);\n";
    initializers << "  {" << std::quoted(field["name"].dump()) << ", "
                 << (field["json_type"].text() == "boolean" ? "true" : "false") << ", &" << name << "},\n";
    fields.push(object({{"field", field}, {"binding", slot["record"]}, {"entry", Json::string(name)},
        {"emission_file", Json::string(field_dir.filename().string() + "/emission.json")},
        {"emission_sha256", Json::string(binding_admission::file_pin(field_dir / "emission.json"))},
        {"source_file", Json::string(file)}, {"source_sha256", Json::string(sha256(source))}}));
  }
  header << "inline constexpr ReportField report_fields[] = {\n" << initializers.str() << "};\n";
  save(dir / "projection.json", canonical(object({
      {"schema", Json::string("unllm.named-file-report-projection/1")},
      {"package", decision["package"]}, {"task_sha256", decision["task_sha256"]},
      {"input", Json::string("shared_complete_byte_snapshot")}, {"fields", fields}})));
  compile(bundle, dir, object({{"source", Json::string(header.str())}, {"bricks", bricks}}),
          scalar_file_driver, {"Qt6Core"}, options);
}

inline void build_scalar_file(const fs::path &pkg, const fs::path &dir,
                              const Json &task, const Json &decision) {
  check(decision["status"].text() == "selected" &&
        decision["eligible"].size() == requested_file_fields(task).size(),
        "File report emission requires one qualified binding for each requested result");
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto bundle = pkg / "bundle";
  Args options{"-DUNLLM_SCALAR_MAX_BYTES=" + task["input"]["max_bytes"].dump()};
  if (named_file_report(task)) {
    build_named_file_report(bundle, bin, dir, task, decision, options);
  } else {
    const auto plan = emit_scalar_field(bundle, bin, dir, task, decision["eligible"].at(0)["raw"]);
    if (task["output"]["json_type"].text() == "boolean") options.push_back("-DUNLLM_SCALAR_BOOLEAN");
    compile(bundle, dir, plan, scalar_file_driver, {"Qt6Core"}, options);
  }
}

} // namespace v5
