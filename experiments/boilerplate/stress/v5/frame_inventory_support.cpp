#include "frame_inventory_driver.h"
#include "frame_inventory_support.h"
#include "reviewed_frame_intake.h"
#include "reviewed_bulk_frame_union.h"
#include "qualified_binding_view.h"

#include <set>
#include <sstream>

using namespace v5;
using binding_admission::object;
namespace {
struct SelectedField {
  Json requested, qualified, environment;
};

void validate_shape(const Json &task) {
  fields_only(task, {"schema", "input_type", "max_input_bytes", "first_frame", "output_type", "publication", "fields", "admission"});
  check(task["schema"].text() == "unllm.frame-inventory-task/1" && task["input_type"].text() == "application/zstd" &&
            task["output_type"].text() == "application/json" && task["first_frame"].text() == "standard" &&
            task["publication"].text() == "replace_on_success_preserve_on_failure" &&
            task["max_input_bytes"].is_integer() && task["max_input_bytes"].integer() > 0 &&
            task["max_input_bytes"].integer() <= 4096, "Unsupported standard-frame file task");
  const auto fields = task["fields"];
  check(fields.is_array() && fields.size() > 0 && fields.size() <= 8, "Expected a bounded set of frame fields");
  std::set<std::string> names, outputs;
  for (const auto &field : fields.items()) {
    fields_only(field, {"field", "unit", "tags", "output_name", "projection"});
    const auto name = required_text(field, "field"), unit = required_text(field, "unit");
    for (const auto &identifier : {name, unit})
      check(identifier.size() <= 48 && identifier.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == identifier.npos,
            "Invalid frame field or unit");
    check(names.insert(name).second && (canonical(field["tags"]) == R"(["known","invalid"])" ||
            canonical(field["tags"]) == R"(["known","unknown","invalid"])"), "Duplicate frame field or unsupported tags");
    const bool projected = field.contains("projection") || field.contains("output_name");
    const auto output = projected ? required_text(field, "output_name") : name;
    check(outputs.insert(output).second && output.size() <= 48 &&
              output.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == output.npos,
          "Invalid or repeated report output name");
    if (projected) {
      const auto projection = required_text(field, "projection");
      check(projection == "byte_count" ||
                (projection == "remaining_input_bytes" && unit == "compressed_first_frame_bytes"),
            "The report projection requires a compatible byte-count unit");
    }
  }
}

std::vector<SelectedField> select_fields(const binding_admission::Package &package,
                                         const Json &view, const Json &authority, const Json &task) {
  const auto file = required_text(view, "record");
  check(view["version"].text() == "unllm.frame-metadata-ordinary/1" &&
            file == "evidence/frame-metadata/ordinary-review.json" &&
            authority["ordinary_review"]["sha256"].text() == package.pin(file) &&
            view["parent_sha256"].text() == authority["parent"]["sha256"].text() &&
            view["decision_sha256"].text() == authority["decision"]["sha256"].text(),
        "Frame catalog lineage differs from the pinned review");
  const auto review = package.json(file);
  check(review["schema"].text() == view["version"].text() &&
            canonical(review["members"]) == canonical(authority["members"]) &&
            canonical(review["production_activation"]) == "false" &&
            canonical(review["decision"]) == canonical(authority["decision"]),
        "Ordinary frame review differs from the return");
  const auto contract = review["contract"];
  check(contract["max_input_bytes"].is_integer() &&
            task["max_input_bytes"].integer() <= contract["max_input_bytes"].integer() &&
            contract["extent"].text() == "first standard frame only" &&
            contract["skippable_frames"].text() == "out_of_scope" &&
            contract["numeric_payload"].text() == "Unsigned 64-bit count carried only with the known tag",
        "Requested frame scope exceeds the review");
  const auto raw = package.json("bundle/providers/contracts.json")["providers"];
  PinnedDatabase db(package.root / "contracts.sqlite", package.pin("contracts.sqlite"));
  const binding_admission::QualifiedBindingView qualified(package);
  std::vector<SelectedField> selected;
  for (const auto &requested : task["fields"].items()) {
    const auto field = required_text(requested, "field");
    SelectedField match;
    for (const auto &member : authority["members"].items()) {
      const auto record = member["binding"], key = record["key"];
      const auto ref = required_text(member, "manifest");
      const auto path = fs::path(ref).parent_path().string() + "/";
      const auto scope = package.json(path + "scope.json");
      if (scope["field"].text() != field || scope["unit"].text() != requested["unit"].text() ||
          canonical(contract["outputs"][field]["tags"]) != canonical(requested["tags"])) continue;
      const auto result = qualified.select(db.get(), raw, required_text(key, "binding_id"),
            "in:" + required_text(task, "input_type"), "out:" + required_text(task, "output_type"),
            {"postconditions", "refinements", "effects"});
      if (result.null()) continue;
      check(match.qualified.null() && canonical(result["record"]) == canonical(record) &&
                result["manifest_sha256"].text() == member["manifest_sha256"].text() &&
                canonical(scope["contract"]) == canonical(contract) &&
                canonical(scope["decision"]) == canonical(authority["decision"]) &&
                canonical(scope["raw"]) == canonical(result["raw"]), "Crossed or ambiguous frame field binding");
      const auto integration = package.json(path + "integration.json");
      const auto environment = package.json(path + "environment.json");
      check(canonical(integration["ordinary_complete"]) == "1" &&
                canonical(integration["baseline_complete"]) == "0" &&
                canonical(integration["exact_removal_complete"]) == "0" &&
                canonical(integration["raw"]) == canonical(result["raw"]) &&
                integration["header_sha256"].text() == record["header_sha256"].text() &&
                integration["runtime_sha256"].text() == environment["runtime"]["sha256"].text(),
            "Incomplete frame ordinary and exact-removal evidence");
      match = {requested, result, environment};
    }
    if (match.qualified.null()) return {};
    selected.push_back(match);
  }
  return selected;
}

void verify_environment(const Json &environment, const fs::path &material) {
  const auto signed_header = environment["signed_header"], tools = environment["toolchain"];
  auto verify = [](const fs::path &path, const Json &digest) {
    check(binding_admission::file_pin(path) == digest.text(), "Frame runtime or tool differs: " + path.string());
  };
  verify(material.empty() ? fs::path(required_text(signed_header, "path")) : material / "zstd.h",
         signed_header["sha256"]);
  verify("/usr/include/zstd.h", signed_header["sha256"]);
  verify("/usr/bin/c++", tools["compiler"]["sha256"]);
  verify(required_text(tools["qtcore"], "path"), tools["qtcore"]["sha256"]);
  verify("/usr/lib/libc.so.6", environment["closure"]["libc.so.6"]);
  verify("/usr/lib/ld-linux-x86-64.so.2", environment["closure"]["loader"]);
}

void build(const binding_admission::Package &package, const fs::path &dir,
           const Json &task, const std::vector<SelectedField> &selected, const fs::path &material) {
  const auto bin = fs::canonical("/proc/self/exe").parent_path();
  const auto runtime = selected.front().environment["runtime"];
  const auto library = material.empty() ? fs::path(required_text(runtime, "path")) : material / "libzstd.so.1";
  check(library.filename() == "libzstd.so.1" && binding_admission::file_pin(library) == runtime["sha256"].text(),
        "Frame runtime differs from its pin");
  fs::create_directory(dir / "runtime");
  fs::copy_file(library, dir / "runtime/libzstd.so.1");
  check(binding_admission::file_pin(dir / "runtime/libzstd.so.1") == runtime["sha256"].text(),
        "Prepared frame runtime differs");
  auto bricks = Json::array();
  Args options{"-std=c++20", "-Wl,-rpath,$ORIGIN/runtime"};
  std::ostringstream declarations, fields;
  declarations << "#include <string_view>\n"
      << "enum class Projection { tagged, byte_count, remaining_input_bytes };\n"
      << "struct FrameField { const char *name; const char *output_name; std::string_view unit; "
         "Projection projection; bool unknown_allowed; "
         "void (*read)(const char *, const char *); };\n"
      << "inline constexpr int max_input_bytes = " << task["max_input_bytes"].integer() << ";\n";
  for (std::size_t i = 0; i < selected.size(); ++i) {
    const auto &field = selected[i];
    verify_environment(field.environment, material);
    check(canonical(field.environment["runtime"]) == canonical(runtime), "Frame fields use different runtimes");
    const auto raw = field.qualified["raw"];
    const auto stage = dir / required_text(field.requested, "field");
    fs::create_directory(stage);
    auto candidates = Json::array();
    candidates.push(raw);
    const auto requirement = object({{"outcome", raw["effect"]}, {"parameters", Json::object()},
                                     {"uncovered", Json::array()}});
    const auto plan = emit_requirements(package.root / "bundle", bin, stage, task["input_type"].text(),
                            task["output_type"].text(), requirement, candidates, {}, {}, false, false)["providers"].at(0);
    const auto steps = plan["plan"]["steps"];
    check(plan["status"].text() == "complete" && plan["uncovered"].size() == 0 &&
              steps.size() == 1 && steps.at(0)["provider"].text() == raw["id"].text(),
          "Ordinary planner did not emit the qualified direct frame binding");
    const auto entry = "read_metadata_" + std::to_string(i);
    auto source = required_text(plan, "source");
    const auto signature = source.find("inline void component_0(");
    check(signature != source.npos, "Ordinary component entry missing");
    source.replace(signature, std::string_view("inline void component_0").size(), "void " + entry);
    const auto file = entry + ".cpp";
    save(dir / file, source);
    options.push_back(file);
    bricks.push(raw["brick"]);
    declarations << "void " << entry << "(const char *, const char *);\n";
    const auto projected = field.requested.contains("projection");
    const auto output_name = projected ? field.requested["output_name"] : field.requested["field"];
    const auto projection = projected ? field.requested["projection"].text() : "tagged";
    fields << "  {" << field.requested["field"].dump() << ", " << output_name.dump()
           << ", " << field.requested["unit"].dump() << ", Projection::" << projection << ", "
           << (field.requested["tags"].size() == 3 ? "true" : "false") << ", &" << entry << "},\n";
  }
  declarations << "inline constexpr FrameField frame_fields[] = {\n" << fields.str() << "};\n";
  options.push_back((dir / "runtime/libzstd.so.1").string());
  compile(package.root / "bundle", dir, object({{"source", Json::string(declarations.str())}, {"bricks", bricks}}),
          frame_inventory_driver, {"Qt6Core", "json-c"}, options);
}
}

namespace v5 {
void validate_frame_inventory(const Json &task) {
  validate_shape(task);
  if (task.contains("admission")) {
    const auto request = required_text(task["admission"], "request");
    const auto replay = ground_frame_inventory(request, {});
    check(!replay.task.null() && canonical(replay.task) == canonical(task),
          "Cited requirements differ from the confirmed frame inventory");
  }
}

int build_frame_inventory(const fs::path &pkg, const std::string &pin,
                          const Json &task, const fs::path &dir, const Json &authority,
                          const std::string &authority_pin, const fs::path &material, const Json &union_return) {
  validate_frame_inventory(task);
  const auto target = authority["catalog"], parent = authority["parent"];
  check(authority["schema"].text() == "unllm.frame-metadata-return/1" &&
            authority["status"].text() == "verified" && canonical(authority["production_activation"]) == "false",
        "Expected a verified local frame return");
  const binding_admission::Package package{pkg, pinned_json(pkg / "manifest.json", pin)};
  if (union_return.null()) {
    const auto selected_catalog = pin == target["sha256"].text() ? target : parent;
    check(selected_catalog["sha256"].text() == pin && selected_catalog["path"].text() == pkg.string(),
          "Catalog is outside the isolated frame return");
  } else {
    verify_frame_union_return(package, pin, authority, union_return);
  }
  const auto view = package.manifest["interfaces"]["frame_metadata"];
  check(fs::create_directory(dir), "Use a fresh frame build directory");
  const auto selected = view.null() ? std::vector<SelectedField>{} : select_fields(package, view, authority, task);
  auto bindings = Json::array();
  for (const auto &field : selected)
    bindings.push(object({{"field", field.requested}, {"qualified", field.qualified}, {"runtime", field.environment["runtime"]}}));
  auto decision = object({{"status", Json::string(selected.empty() ? "no_qualified_provider" : "selected")},
                          {"task_sha256", Json::string(digest(task))}, {"catalog_sha256", Json::string(pin)},
                          {"bindings", bindings}, {"return_sha256", Json::string(authority_pin)}});
  if (selected.empty()) {
    decision.set("requested_fields", task["fields"]);
    decision.set("diagnostic", Json::string(view.null()
        ? "This catalog has no reviewed first-frame metadata interface."
        : "No complete set of reviewed frame fields matches the requested units and tags."));
  }
  save(dir / "decision.json", canonical(decision));
  if (selected.empty()) return 2;
  verify_bundle(pkg, pin);
  build(package, dir, task, selected, material);
  return 0;
}
} // namespace v5
