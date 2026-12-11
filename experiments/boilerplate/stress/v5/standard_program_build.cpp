#include "standard_program_build.h"
#include "catalog_predicate_intent.h"
#include "integer_polynomial_plan.h"
#include "qualified_binding_view.h"
#include "signed_bitwise_driver.h"
#include "signed_bitwise_search.h"
#include "standard_file_profile_source.h"
#include "standard_program_sql.h"
#include "standard_program_transport.h"
#include "standard_program_validation_source.h"
#include "transactional_file_driver.h"
#include <map>
#include <regex>
#include <sstream>

namespace v5 {
namespace {
using binding_admission::object;
using binding_admission::Package;
constexpr auto projection = "unllm.standard-program-bindings/1";
constexpr auto service = "standard_program_service.h", catalog_transport = "standard_program_transport.h";
// This member is part of the producer's v1 evidence bundle.
constexpr auto catalog_transport_sha256 = "d1139f886b0b572c65bbf10427a54508cc39556042cf58b062b60f3f6aa5cc52";
constexpr auto validation = "standard_program_validation.h";
namespace sql = unllm::standard_program::sql;
namespace conversion = unllm::file_conversion;
constexpr auto callable = "unllm::standard_program::invoke";

bool bounded_effects(const Json &effects) {
  const std::set<std::string> admitted{"bounded_value_only", "no_callable_designators", "fresh_inputs"};
  std::set<std::string> seen;
  if (!effects.is_array()) return false;
  for (const auto &effect : effects.items())
    if (!admitted.contains(effect.text()) || !seen.insert(effect.text()).second) return false;
  return seen.contains("bounded_value_only");
}

Json s(const std::string &value) { return Json::string(value); }
bool same(const Json &left, const Json &right) { return canonical(left) == canonical(right); }
bool bounded_integer_effects(const Json &effects) {
  if (!effects.is_array() || effects.size() != 2) return false;
  std::set<std::string> names;
  for (const auto &effect : effects.items()) names.insert(effect.text());
  return names == std::set<std::string>{"bounded_integer_input", "atomic_destination_only"};
}

Json checked_integer_scope(const Json &profile, const Json &signature) {
  const auto shape = unllm::standard_program::signature_from(
      QJsonDocument::fromJson(QByteArray::fromStdString(canonical(signature))).object());
  const auto scope = profile["scope"];
  const auto lower = scope["minimum"], upper = scope["maximum"], zero = scope["exclude_zero"];
  const auto output_bytes = profile["output_file_limit_bytes"];
  const auto magnitude = shape.limits.magnitude;
  check(profile["wire"].text() == "pari-gen-int-to-gen-int/1" &&
            profile["from"].text() == "application/json" && profile["to"].text() == "application/json" &&
            output_bytes.is_integer() && output_bytes.integer() > 0 &&
            output_bytes.integer() <= unllm::standard_program::max_output_bytes &&
            scope.size() == 5 && scope["argument_type"].text() == "PARI GEN t_INT" &&
            scope["result_type"].text() == "PARI GEN t_INT" &&
            lower.is_integer() && upper.is_integer() && lower.integer() >= -magnitude &&
            upper.integer() <= magnitude && lower.integer() <= upper.integer() && zero.is_boolean() &&
            shape.arguments.size() == 1 && shape.arguments.front() == QSet<QString>{"integer"} &&
            shape.values.size() == 1 && shape.values.front() == QSet<QString>{"integer"} &&
            shape.required == 1 && !shape.limits.tagged_integers && shape.nonzero.contains(0) == zero.flag(),
        "Unreviewed bounded signed-integer file scope");
  return scope;
}

bool sha(const std::string &value) {
  return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos;
}

const conversion::Wire *conversion_wire(const Json &goal) {
  if (goal["version"].text() != conversion::version) return nullptr;
  const auto &wire = conversion::single_frame_gif;
  const auto signature = goal["signature"];
  check(goal["wire"].text() == wire.id && signature.is_object() && signature.size() == 2 &&
            signature["from"].text() == wire.from && signature["to"].text() == wire.to,
        "Unknown or crossed raw file wire");
  return &wire;
}

bool file_effects(const Json &effects) {
  return effects.is_array() && effects.size() == 1 && effects.at(0).text() == "atomic_destination_only";
}

void fields(const Json &value, std::initializer_list<const char *> expected) {
  check(value.is_object() && value.size() == expected.size(), "Unexpected standard program fields");
  for (const auto *key : expected) check(value.contains(key), "Missing standard program field " + std::string(key));
}

std::string artifact_name(const std::string &name) {
  check(std::regex_match(name, std::regex("[A-Za-z0-9][A-Za-z0-9_.+-]{0,127}")) &&
            name.find("..") == name.npos, "Invalid standard runtime artifact name");
  return name;
}

std::map<std::string, fs::path> artifact_paths(const Json &runtime) {
  if (runtime.contains("shared_files")) fields(runtime, {"entry", "files", "shared_files"});
  else fields(runtime, {"entry", "files"});
  const auto name = artifact_name(required_text(runtime, "entry"));
  const auto pin = required_text(runtime["files"], name);
  check(sha(pin) && runtime["files"].is_object() && runtime["files"].size() <= 64, "Invalid standard runtime inventory");
  std::set<std::string> shared;
  if (runtime.contains("shared_files")) {
    check(runtime["shared_files"].is_array(), "Invalid shared standard library inventory");
    for (const auto &file : runtime["shared_files"].items()) {
      const auto library = artifact_name(file.text());
      check(library != name && runtime["files"].contains(library) && shared.insert(library).second,
            "Shared standard library crosses the exact runtime closure");
    }
  }
  std::map<std::string, fs::path> result;
  for (const auto &[file, hash] : runtime["files"].members()) {
    check(sha(hash.text()), "Invalid standard runtime artifact pin");
    const auto base = shared.contains(file) ? fs::path("bundle/runtime/standard-libraries") / hash.text() :
        fs::path("bundle/runtime/standard-programs") / pin;
    result.emplace(file, base / artifact_name(file));
  }
  return result;
}

fs::path verify_member(const Package &pkg, const std::string &relative, const std::string &pin) {
  const auto path = pkg.root / relative;
  check(sha(pin) && pkg.pin(relative) == pin && fs::is_regular_file(path) && fs::canonical(path) == path &&
            binding_admission::file_pin(path) == pin, "Crossed standard package member: " + relative);
  return path;
}

Json measured_execution_profile(const Json &runtime) {
  // The qualified closure carries file pins, not an execution profile.
  // The producer established the address-space bound for this Go runtime.
  // The consumer's matching replays established the allocator setting.
  constexpr auto miller = "d48297da9e23a51a3f9430c99b031c4023f7f531d472ca4c04543756877d37a3";
  constexpr auto image = "5deff329bc5d68dd26cab6b9256322c491ddb5aa3d3be3ac96cf3a64ed033d66";
  for (const auto &member : runtime["shared_files"].items()) {
    const auto library = runtime["files"][member.text()].text();
    if (library != miller && library != image) continue;
    const bool image_runtime = library == image;
    auto profile = object({{"schema", s("unllm.standard-execution-profile/1")},
        {"scope", s("verified_shared_runtime")}, {"shared_runtime_sha256", s(library)},
        {"address_space_bytes", Json::number(std::int64_t{image_runtime ? 1024 : 1408} * 1024 * 1024)},
        {"cpu_count", Json::number(1)}, {"cpu_seconds", Json::number(12)}, {"wall_time_ms", Json::number(24000)},
        {"file_size_bytes", Json::number(image_runtime ? conversion::single_frame_gif.output_bytes : 1024 * 1024)},
        {"malloc_arena_max", Json::number(1)},
        {"core_file_bytes", Json::number(0)}, {"network", Json::boolean(false)},
        {"producer_startup_evidence_sha256", s(image_runtime ?
            "84566877961878cb538cf23a91128cd0804cf50cc362372cabeb09b96a8eda1c" :
            "f8a28d23cbcfa4de013ca9bcf1d1f2ced55c6ec320132d74f2fe44ef08e7d9d3")}});
    if (!image_runtime)
      profile.set("consumer_replay_sha256", s("e15ce24f88649296f07af1ba7b8f20156db7cd86e1de8b46135505ef8ca0c3fe"));
    return profile;
  }
  return {};
}

Json checked_selection(const Package &pkg, const Json &record, bool development,
                       const conversion::Wire *wire, bool stream_child = false,
                       bool allow_absent = false) {
  const std::string ports_in = wire ? std::string("in:") + wire->from : "in:application/json";
  const std::string ports_out = wire ? std::string("out:") + wire->to : "out:application/json";
  const auto id = required_text(record, "logical_id");
  const bool bounded_integer = !wire && !development && bounded_integer_effects(record["effects"]);
  check(sha(id) && sha(required_text(record, "contract_sha256")) &&
            sha(required_text(record, "binding_sha256")) && sha(required_text(record, "standard_sha256")) &&
            std::regex_match(required_text(record, "standard_anchor"), std::regex("[A-Za-z0-9_.:/+*<>=!?%-]{1,200}")) &&
            (wire ? file_effects(record["effects"]) : bounded_integer || bounded_effects(record["effects"])),
        "Invalid standard behavior scope");
  auto report = object({{"descriptor", record}});
  const auto rows = pkg.json("bundle/providers/contracts.json")["providers"];
  Json raw;
  if (development) {
    raw = binding_admission::exact_row(rows, "id", required_text(record, "development_binding"));
    const auto key = object({{"binding_id", raw["id"]}, {"component_id", raw["brick"]},
                             {"from", raw["from"]}, {"to", raw["to"]}});
    check(digest(raw) == record["binding_sha256"].text() && digest(key) == id &&
              record["contract_sha256"].text() == V5_STANDARD_SERVICE_SHA256, "Development scope crosses its standard binding");
  } else {
    const auto inventory = pkg.json("qualified-bindings.json")["records"];
    Json entry;
    for (const auto &member : inventory.items()) {
      if (member["binding"]["logical_id"].text() != id) continue;
      check(entry.null(), "Duplicate standard logical binding");
      entry = member;
    }
    const auto binding = entry["binding"];
    check(!entry.null() && same(binding["binding_sha256"], record["binding_sha256"]) &&
              same(binding["contract_sha256"], record["contract_sha256"]), "Standard descriptor crosses its qualified binding");
    const PinnedDatabase db(pkg.root / "contracts.sqlite", pkg.pin("contracts.sqlite"));
    const binding_admission::QualifiedBindingView qualified(pkg);
    std::set<std::string> properties{"postconditions"};
    if (wire || bounded_integer || allow_absent) properties.insert("effects");
    const auto exact = qualified.select(db.get(), rows, required_text(binding["key"], "binding_id"),
                                        ports_in, ports_out, properties, allow_absent);
    if (allow_absent && exact.null()) return {};
    check(!exact.null() && same(exact["record"], binding), "Standard program lacks its exact admitted row");
    const auto contract_path = required_text(entry, "contract");
    check(pkg.pin(contract_path) == binding["contract_sha256"].text(), "Selected claim crosses its contract");
    const auto claims = pkg.json(contract_path)["claims"];
    if (stream_child) report.set("checked_claims", claims);
    const auto directory = fs::path(required_text(entry, "manifest")).parent_path();
    const auto scope = pkg.json((directory / "scope.json").generic_string())["candidate"];
    check(scope["profile"]["id"].text() == "standard-program-file/1" &&
              same(scope["adapter_sha256"], binding["header_sha256"]) &&
              same(scope["operation"], exact["raw"]["effect"]), "Scoped standard implementation differs");
    for (const auto *key : {"operation", "standard_anchor", "standard_sha256", "signature", "effects", "runtime"})
      check(same(scope["standard_program"][key], record[key]), "Qualified standard scope differs on " + std::string(key));
    if (record["signature"]["schema"].text() == sql::schema && bounded_effects(record["effects"])) {
      const auto signature = QJsonDocument::fromJson(QByteArray::fromStdString(canonical(record["signature"]))).object();
      if (sql::integer_list_overlap_wire(sql::signature_from(signature))) {
        const auto postcondition = claims["postconditions"];
        const auto detail = postcondition["detail"].text();
        const auto relation = catalog_predicate::read(detail,true).relation;
        const auto requirements = catalog_output::read(detail,true);
        if (postcondition["status"].text() == "observed" && claims["effects"]["status"].text() == "observed" &&
            relation == catalog_predicate::Relation::any_common &&
            std::ranges::all_of(requirements,[](const auto &requirement) {
              return requirement.kind == catalog_output::Kind::result_type;
            }))
          report.set("input_projection", object({{"version", s("unllm.empty-integer-overlap-input/1")},
              {"law", s("Empty operands receive a bounded integer absent from the other operand.")},
              {"contract_sha256", binding["contract_sha256"]}, {"observed_postcondition", postcondition}}));
      }
    }
    if (bounded_integer)
      report.set("integer_scope", checked_integer_scope(scope["profile"], record["signature"]));
    if (wire) {
      const auto profile = scope["profile"];
      if (profile["wire"].text() != wire->id) return {};
      check(profile["from"].text() == wire->from && profile["to"].text() == wire->to &&
                profile["scope"].text() == wire->scope &&
                same(profile["output_file_limit_bytes"], Json::number(wire->output_bytes)),
            "Qualified file wire differs from the admitted scope");
      report.set("file_wire", object({{"id", s(wire->id)}, {"scope", s(wire->scope)},
          {"input_bytes", Json::number(wire->input_bytes)}, {"output_bytes", Json::number(wire->output_bytes)}}));
    }
    raw = exact["raw"];
    report.set("qualified", binding);
  }
  check(raw["from"].text() == ports_in && raw["to"].text() == ports_out &&
            raw["call"].text() == callable && raw["header"].text() == service &&
            raw["args"].is_array() && raw["args"].size() == 0, "Wrong ordinary standard service port or ABI");
  for (const auto &[file, pin] : {std::pair{service, V5_STANDARD_SERVICE_SHA256}, {catalog_transport, catalog_transport_sha256}}) {
    check(!fs::exists(fs::symlink_status(pkg.root / "bundle/providers" / file)), "Standard header is shadowed");
    verify_member(pkg, std::string("bundle/headers/") + file, pin);
  }
  const auto runtime = record["runtime"];
  const auto artifacts = artifact_paths(runtime);
  for (const auto &[name, path] : artifacts)
    (void)verify_member(pkg, path.generic_string(), runtime["files"][name].text());
  if (runtime["shared_files"].size() > 0) {
    const auto dynamic = run({"/usr/bin/readelf", "-dW", pkg.root / artifacts.at(runtime["entry"].text())});
    check(dynamic.find("Library runpath: [$ORIGIN]") != dynamic.npos ||
              dynamic.find("Library rpath: [$ORIGIN]") != dynamic.npos, "Shared standard service lost its private library search");
    for (const auto &file : runtime["shared_files"].items()) {
      const auto name = file.text();
      const auto library = run({"/usr/bin/readelf", "-dW", pkg.root / artifacts.at(name)});
      check(dynamic.find("Shared library: [" + name + "]") != dynamic.npos &&
                library.find("Library soname: [" + name + "]") != library.npos,
            "Shared standard library does not supply the selected ELF dependency");
    }
  }
  if (!development) {
    const auto profile = measured_execution_profile(runtime);
    if (wire) check(!profile.null() && same(profile["file_size_bytes"], Json::number(wire->output_bytes)),
                    "Selected file wire lacks a verified execution profile");
    if (!profile.null()) report.set("execution_profile", profile);
  }
  report.set("raw", raw);
  return report;
}

template <class Provider, class LawFrom, class Describe, class Search>
Json resolve_composition(const Package &pkg, const Json &records, Json result,
                         LawFrom law_from, Describe describe, Search search) {
  std::vector<Provider> providers;
  std::map<std::string, Json> ordered;
  for (const auto &record : records.items()) {
    const auto id = required_text(record, "logical_id");
    check(sha(id) && ordered.emplace(id, record).second, "Invalid composition projection identity");
  }
  auto considered = Json::array();
  for (const auto &[id, record] : ordered) {
    if (!signed_bitwise::ordered_scalar(record) || !bounded_effects(record["effects"])) continue;
    const auto contract = "evidence/retained-bindings/" + id + "/contract.json";
    check(pkg.pin(contract) == record["contract_sha256"].text(), "Composition evidence crosses its descriptor");
    const auto law = law_from(pkg.json(contract)["claims"]);
    if (!law) continue;
    const auto selected = checked_selection(pkg, record, false, nullptr, true, true);
    const bool eligible = !selected.null() && selected["execution_profile"].null();
    if (eligible) {
      check(law_from(selected["checked_claims"]) == law, "Law differs from the selected qualified contract");
      providers.push_back(describe(selected, *law));
    }
    considered.push(object({{"logical_id", s(id)}, {"operation", record["operation"]},
        {"status", s(eligible ? "qualified" : "unavailable_for_composition")}}));
  }
  const auto plan = search(providers);
  result.set("considered", considered);
  result.set("composition", plan);
  result.set("search_complete", plan["search_complete"]);
  if (!plan["result"].null()) result.set("status", s("selected"));
  else if (!plan["search_complete"].flag()) result.set("status", s("search_budget_exhausted"));
  return result;
}

std::string replace(std::string code, const std::string &search, const std::string &next) {
  const auto offset = code.find(search);
  check(offset != std::string::npos, "Standard driver integration point is missing");
  code.replace(offset, search.size(), next);
  return code;
}

std::string driver(const Json &signature, const Json &runtime, const Json &profile,
                   const conversion::Wire *wire, bool lower_empty_lists, const Json &composition = {}) {
  auto source = replace(transactional_file_driver, "#include \"component.hpp\"", R"cpp(#include "component.hpp"
#include "standard_program_validation.h"
#ifdef UNLLM_SQL_FILE_RUNTIME
#include "standard_program_sql.h"
#endif
#include <QCryptographicHash>
#include <cstdio>
#include <dlfcn.h>
#include <filesystem>
#include <memory>

#ifdef UNLLM_SIGNED_BITWISE_COMPOSITION
#include "signed_bitwise_runtime.h"
#endif

extern "C" int unllm_standard_file_1(const char *input, const char *output) {
  namespace fs = std::filesystem;
  using unllm::standard_program::require;
  auto base = fs::canonical("/proc/self/exe").parent_path() / "runtime";
#ifdef UNLLM_SIGNED_BITWISE_COMPOSITION
  base /= std::to_string(signed_bitwise_runtime::active_slot);
  const auto manifest = QJsonDocument::fromJson(QByteArray::fromBase64("@runtime@")).array()
                            .at(signed_bitwise_runtime::active_slot).toObject();
#else
  const auto manifest = unllm::standard_program::document(QByteArray::fromBase64("@runtime@"));
#endif
  const auto files = manifest["files"].toObject();
  for (const auto &member : fs::directory_iterator(base))
    require(files.contains(QFile::decodeName(member.path().filename().c_str())), "Unreviewed runtime member");
  for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
    const auto path = base / it.key().toStdString();
    QFile file(QFile::decodeName(path.c_str()));
    QCryptographicHash digest(QCryptographicHash::Sha256);
    require(fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path &&
                file.open(QIODevice::ReadOnly) && file.size() <= 64 * 1024 * 1024 && digest.addData(&file) &&
                it.value().toString().toLatin1() == digest.result().toHex(), "Standard runtime file changed");
  }
  const auto entry = base / manifest["entry"].toString().toStdString();
  std::unique_ptr<void, int(*)(void*)> module(dlopen(entry.c_str(), RTLD_NOW | RTLD_LOCAL), dlclose);
  require(static_cast<bool>(module), "Failed to load the exact standard runtime");
  const auto function = reinterpret_cast<int(*)(const char*, const char*)>(dlsym(module.get(), "unllm_standard_file_1"));
  require(function != nullptr, "Standard runtime lacks the file ABI");
  return function(input, output);
}
)cpp");
  source = replace(std::move(source), "    component_0(arguments[1], temporary.c_str());", R"cpp(
    using namespace unllm::standard_program;
    require(fs::is_regular_file(arguments[1]), "Standard input must be a regular file");
#if defined(UNLLM_SIGNED_BITWISE_COMPOSITION)
    signed_bitwise_runtime::evaluate(read_bytes(arguments[1],sql::max_file_bytes), temporary,
        document(QByteArray::fromBase64("@composition@")),
        [](const char *input,const char *output){component_0(input,output);});
#elif defined(UNLLM_ORDERED_FILTER)
    const auto shape = document(QByteArray::fromBase64("@signature@"));
    const auto sig = sql::signature_from(shape);
    sql::filter_file(read_bytes(arguments[1],sql::max_file_bytes),temporary,sig,
                     UNLLM_ORDERED_FILTER==2 ? sql::ElementLift::singleton : sql::ElementLift::scalar,
                     UNLLM_FILTER_COUNT,
                     [](const char *source,const char *target){component_0(source,target);});
#else
#if defined(UNLLM_RAW_FILE_RUNTIME)
    const auto input = read_bytes(arguments[1], UNLLM_RAW_INPUT_BYTES);
#elif defined(UNLLM_SQL_FILE_RUNTIME)
    const auto shape = document(QByteArray::fromBase64("@signature@"));
    const auto sig = sql::signature_from(shape);
    const auto sql_input = read_bytes(arguments[1], sql::max_file_bytes);
    const auto prepared = @empty_overlap@ ? sql::lower_empty_integer_overlap(sql_input,sig) :
                                            sql::OverlapInput{sql_input,sql::validate_file(sql_input,sig)};
    const auto &input = prepared.bytes;
    const auto &ids = prepared.rows;
#else
    const auto shape = document(QByteArray::fromBase64("@signature@"));
    const auto sig = signature_from(shape);
    const auto input = read_bytes(arguments[1], max_input_bytes);
    const auto ids = validate_file(input, sig);
#endif
    QTemporaryFile snapshot;
    require(snapshot.open() && snapshot.write(input) == input.size() && snapshot.flush(), "Failed to stage the admitted input");
    const auto input_path = QFile::encodeName(snapshot.fileName());
    snapshot.close();
    component_0(input_path.constData(), temporary.c_str());
    require(fs::is_regular_file(fs::symlink_status(temporary)), "Native service replaced the staged output type");
#if defined(UNLLM_RAW_FILE_RUNTIME)
    const auto output = read_bytes(temporary.c_str(), UNLLM_RAW_OUTPUT_BYTES);
    require(output.startsWith(QByteArray::fromHex("89504e470d0a1a0a")), "Standard service did not produce a PNG");
#elif defined(UNLLM_SQL_FILE_RUNTIME)
    const auto output = read_bytes(temporary.c_str(), max_output_bytes);
    sql::validate_file(output, sig, &ids);
#else
    const auto output = read_bytes(temporary.c_str(), max_output_bytes);
    validate_file(output, sig, &ids);
#endif
#endif
)cpp");
  source = replace(std::move(source), "@empty_overlap@", lower_empty_lists ? "true" : "false");
  source = replace(std::move(source), "@composition@",
      QByteArray::fromStdString(canonical(composition)).toBase64().toStdString());
  // The composed and single-service branches share the closure validator.
  const auto runtime_text = QByteArray::fromStdString(canonical(runtime)).toBase64().toStdString();
  while (source.find("@runtime@") != std::string::npos)
    source = replace(std::move(source), "@runtime@", runtime_text);
  const auto signature_text = QByteArray::fromStdString(canonical(signature)).toBase64().toStdString();
  while (source.find("@signature@") != std::string::npos)
    source = replace(std::move(source), "@signature@", signature_text);
  if (!profile.null()) {
    source = replace(std::move(source), "int main(int count, char **arguments) {",
        std::string(standard_file_profile_source) + R"cpp(
int main(int count, char **arguments) {
  if (count == 2 && std::string_view(arguments[1]) == "--standard-file-worker") {
    try {
      component_0("/input", "/result/output");
      return 0;
    } catch (const std::exception &error) {
      std::fprintf(stderr, "%s\n", error.what());
      return 1;
    }
  }
)cpp");
    const auto settings = QByteArray::fromStdString(canonical(profile)).toBase64().toStdString();
    source = replace(std::move(source), "    component_0(input_path.constData(), temporary.c_str());",
        "    invoke_profiled_standard_file(input_path.constData(), temporary.c_str(), "
        "document(QByteArray::fromBase64(\"" + settings + "\")), " +
        (wire ? std::to_string(wire->output_bytes) : "max_output_bytes") + ");");
  }
  return replace(std::move(source), "  } catch (...) {", R"cpp(  } catch (const std::exception &error) {
    std::fprintf(stderr, "Standard file: %s\n", error.what());)cpp");
}
} // namespace

Json standard_filter_projection(const Json &record, const Json &claims, std::string_view relation, bool count) {
  const auto signature=record["signature"], post=claims["postconditions"];
  if (signature["schema"].text()!=sql::schema || signature["kind"].text()!="scalar" ||
      !bounded_effects(record["effects"]) || claims["effects"]["status"].text()!="observed" ||
      post["status"].text()!="observed") return {};
  const auto detail=post["detail"].text();
  const auto observed=catalog_predicate::read(detail,true);
  const auto authored=catalog_output::read(detail,true);
  if (catalog_predicate::name(observed.relation)!=relation ||
      !std::ranges::all_of(authored,[](const auto &requirement) {
        return requirement.kind==catalog_output::Kind::result_type;
      })) return {};
  const auto parsed=sql::signature_from(QJsonDocument::fromJson(
      QByteArray::fromStdString(canonical(signature))).object());
  const auto inputs=signature["arguments"];
  if (parsed.arguments.size()!=2 || parsed.result.scalar!=sql::Scalar::boolean ||
      parsed.result.list || parsed.series_length) return {};
  const bool singleton=relation=="any_common" && sql::integer_list_overlap_wire(parsed) &&
      inputs.at(0)["role"].text()=="list1" && inputs.at(1)["role"].text()=="list2";
  const bool text=(relation=="suffix" || relation=="prefix") &&
      std::ranges::all_of(parsed.arguments,[](const auto &argument) {
        return argument.scalar==sql::Scalar::text && !argument.list && !argument.fixed_extent;
      }) && inputs.at(0)["role"].text()=="string" && inputs.at(1)["role"].text()=="search_string";
  if (!singleton && !text) return {};
  const auto mode=singleton ? "singleton_list" : "scalar_element";
  return object({{"schema",s("unllm.standard-ordered-filter/1")},{"relation",s(std::string(relation))},
      {"predicate_arguments",inputs},{"element_lift",s(mode)},{"source_order",s("first_input")},
      {"multiplicity",s("preserve_first_input_occurrences")},{"predicate_result",signature["result"]},
      {"input_element",s(singleton ? "integer" : "string")},
      {"public_arguments",Json::parse(singleton ? R"(["INTEGER[]","INTEGER[]"])" : R"(["VARCHAR[]","VARCHAR"])")},
      {"result",s(count ? "integer" : singleton ? "list of integer" : "list of string")},
      {"input_schema",s("unllm.standard-arguments/1")},{"result_schema",s("unllm.standard-results/1")},
      {"publication",s("atomic_after_validation")},{"max_rows",Json::number(sql::max_rows)},
      {"max_list_elements",Json::number(parsed.list_elements)},{"predicate_contract_sha256",record["contract_sha256"]}});
}

void validate_standard_goal(const Json &goal) {
  if (goal["version"].text() == unllm::integer_polynomial_goal_version) {
    (void)integer_polynomial::read_goal(goal);
    return;
  }
  if (goal["version"].text() == unllm::signed_bitwise_goal_version) {
    (void)signed_bitwise::read_goal(goal);
    return;
  }
  if (goal["version"].text()==ordered_filter_goal_version) {
    fields(goal,{"version","predicate","relation","result"});
    check(goal["predicate"]["version"].text()==standard_goal_version &&
              (goal["relation"].text()=="any_common" || goal["relation"].text()=="suffix" || goal["relation"].text()=="prefix") &&
              (goal["result"].text()=="values" || goal["result"].text()=="count"), "Invalid ordered filter goal");
    validate_standard_goal(goal["predicate"]);
    return;
  }
  if (goal["version"].text() == conversion::version) {
    fields(goal, {"version", "wire", "signature"});
    (void)conversion_wire(goal);
    return;
  }
  fields(goal, {"version", "operation", "standard_sha256", "signature"});
  const auto operation = required_text(goal, "operation");
  const bool relational = goal["signature"]["schema"].text() == sql::schema;
  static const std::regex identifier("[a-zA-Z][a-zA-Z0-9_.:/-]{0,127}");
  // An SQL operator is an exact catalog key, never executable SQL.
  static const std::regex sql_operator("[-+*/<>=~!@#%^&|?]+(?:__postfix)?");
  check(goal["version"].text() == standard_goal_version && sha(required_text(goal, "standard_sha256")) &&
            operation.size() <= 128 && (std::regex_match(operation, identifier) ||
                (relational && std::regex_match(operation, sql_operator))),
        "Invalid standard program identity");
  const auto signature = QJsonDocument::fromJson(QByteArray::fromStdString(goal["signature"].dump())).object();
  if (relational) (void)sql::signature_from(signature);
  else (void)unllm::standard_program::signature_from(signature);
}

Json resolve_standard_program(const fs::path &root, const std::string &pin, const Json &goal, bool development, bool stream_child) {
  validate_standard_goal(goal);
  const bool bitwise = goal["version"].text() == unllm::signed_bitwise_goal_version;
  const bool polynomial = goal["version"].text() == unllm::integer_polynomial_goal_version;
  check(!(bitwise || polynomial) || !development, "Scalar composition requires ordinary qualified evidence");
  if (goal["version"].text()==ordered_filter_goal_version) {
    check(!development,"Ordered filter requires an ordinary qualified predicate");
    auto result=resolve_standard_program(root,pin,goal["predicate"],false,true);
    result.set("goal_sha256",s(digest(goal)));
    if (result["status"].text()!="selected") return result;
    const auto selected=result["selected"];
    const auto plan=standard_filter_projection(selected["descriptor"],selected["checked_claims"],
                                               goal["relation"].text(),goal["result"].text()=="count");
    check(!plan.null() && selected["execution_profile"].null(),
          "Selected native predicate cannot cover the ordered filter and its public wire");
    result.set("stream_plan",plan);
    return result;
  }
  const auto wire = conversion_wire(goal);
  check(!wire || !development, "Raw file conversion requires ordinary qualified evidence");
  const Package pkg{root, pinned_json(root / "manifest.json", pin)};
  const auto schema = pkg.manifest["schema"].text();
  check(development ? schema == "unllm.standard-program-development/1" :
        schema == "unllm.staged-acquisition/1" && pkg.manifest["contract_version"].text() == "unllm.brick-contract/1",
        "Catalog is outside this standard program build mode");
  auto result = object({{"schema", s("unllm.standard-program-decision/1")}, {"catalog_sha256", s(pin)},
      {"goal_sha256", s(digest(goal))}, {"operation", goal["operation"]}, {"status", s("no_qualified_provider")},
      {"development_only", Json::boolean(development)}, {"search_complete", Json::boolean(true)},
      {"considered", Json::array()}});
  if (wire) result.set("file_wire", goal["wire"]);
  const auto interface = pkg.manifest["interfaces"]["standard_programs"];
  if (interface.null()) return result;
  check(interface["version"].text() == projection && interface["records"].text() == "standard-programs.json",
        "Unsupported standard program projection");
  const auto data = pkg.json("standard-programs.json"), records = data["bindings"];
  check(data["schema"].text() == projection && records.is_array() && records.size() <= 2500,
        "Invalid standard program projection");
  if (bitwise)
    return resolve_composition<signed_bitwise::Provider>(
        pkg, records, result, signed_bitwise::law_from, signed_bitwise::provider_from,
        [&](const auto &providers) { return signed_bitwise::native_plan(signed_bitwise::read_goal(goal), providers); });
  if (polynomial)
    return resolve_composition<integer_polynomial::Provider>(
        pkg, records, result, integer_polynomial::law_from,
        [](const Json &selection, integer_polynomial::Law law) {
          const auto [inputs, output] = signed_bitwise::scalar_domains(selection);
          return integer_polynomial::Provider{selection, law, inputs, output};
        }, [&](const auto &providers) { return integer_polynomial::native_plan(integer_polynomial::read_goal(goal), providers); });
  auto considered = Json::array();
  std::vector<Json> matches;
  std::set<std::string> seen;
  for (const auto &row : records.items()) {
    const auto id = required_text(row, "logical_id");
    check(seen.insert(id).second, "Duplicate standard program projection identity");
    bool hit = same(row["signature"], goal["signature"]) &&
        (wire ? file_effects(row["effects"]) : same(row["operation"], goal["operation"]) &&
            same(row["standard_sha256"], goal["standard_sha256"]));
    if (wire && hit) {
      auto selected = checked_selection(pkg, row, development, wire);
      hit = !selected.null();
      if (hit) matches.push_back(selected);
    } else if (hit) {
      matches.push_back(row);
    }
    considered.push(object({{"logical_id", s(id)}, {"operation", row["operation"]}, {"matches", Json::boolean(hit)}}));
  }
  result.set("considered", considered);
  if (matches.size() > 1) result.set("status", s("ambiguous"));
  if (matches.size() == 1) {
    result.set("selected", wire ? matches.front() : checked_selection(pkg, matches.front(), development, nullptr, stream_child));
    result.set("status", s("selected"));
  }
  return result;
}

namespace {
void stage_runtime(const fs::path &root, const fs::path &staged, const Json &runtime,
                   std::uintmax_t &total_bytes) {
  const auto artifacts = artifact_paths(runtime);
  for (const auto &[name, path] : artifacts) {
    const auto size = fs::file_size(root / path);
    check(size <= max_standard_artifact_bytes &&
              total_bytes + size <= 2 * max_standard_artifact_bytes,
          "Pinned standard runtime exceeds the build staging byte limit");
    total_bytes += size;
  }
  fs::create_directory(staged);
  for (const auto &[name, path] : artifacts) {
    fs::copy_file(root / path, staged / name);
    check(binding_admission::file_pin(staged / name) == runtime["files"][name].text(), "Copied standard artifact changed");
  }
  const auto entry = staged / required_text(runtime, "entry");
  std::istringstream symbols(run({"/usr/bin/nm", "-D", "--defined-only", "--format=posix", "--", entry}));
  std::string line;
  bool exported = false;
  while (std::getline(symbols, line))
    exported = exported || line.starts_with("unllm_standard_file_1 T ");
  check(exported, "Exact native standard service does not export unllm_standard_file_1");
}

Json emit_exact_service(const fs::path &root, const fs::path &tools, const fs::path &directory,
                        const Json &raw, const conversion::Wire *wire = nullptr) {
  auto eligible = Json::array();
  eligible.push(raw);
  const auto plans = emit_requirements(root / "bundle", tools, directory,
      wire ? wire->from : "application/json", wire ? wire->to : "application/json",
      object({{"outcome", raw["effect"]}, {"parameters", Json::object()}, {"uncovered", Json::array()}}),
      eligible, {}, {}, false, false)["providers"];
  check(plans.size() == 1, "Ordinary planner did not emit the standard program");
  const auto plan = plans.at(0), steps = plan["plan"]["steps"];
  check(plan["status"].text() == "complete" && plan["uncovered"].is_array() && plan["uncovered"].size() == 0 &&
            steps.size() == 1 && same(steps.at(0)["provider"], raw["id"]), "Ordinary emitter changed the standard binding");
  return plan;
}

void write_sql_validator(const fs::path &directory) {
  check(sha256(standard_program_sql_source) == V5_STANDARD_SQL_SHA256,
        "Embedded relational SQL validator differs from its build pin");
  save(directory / "standard_program_sql.h", standard_program_sql_source);
}

int build_composition(const fs::path &root, const std::string &pin, const Json &goal, const Json &plan,
                  const fs::path &directory, const fs::path &tools) {
  const auto staged = directory / "runtime";
  fs::create_directory(staged);
  fs::create_directory(directory / "calls");
  std::uintmax_t total_bytes = 0;
  std::map<std::string, std::size_t> slots;
  std::set<std::string> bricks;
  auto runtimes = Json::array(), emitted = Json::array(), execution = Json::array();
  Json shared_plan;
  for (const auto &step : plan["steps"].items()) {
    const auto selected = step["selected"], descriptor = selected["descriptor"], raw = selected["raw"];
    const auto logical = required_text(descriptor, "logical_id");
    const auto [position, fresh] = slots.emplace(logical, slots.size());
    const auto slot = position->second;
    if (fresh) {
      const auto name = std::to_string(slot);
      const auto work = directory / "calls" / name;
      fs::create_directory(work);
      const auto call = emit_exact_service(root, tools, work, raw);
      if (shared_plan.null()) shared_plan = call;
      check(same(shared_plan["source"], call["source"]),
            "H2 calls do not share the standard file ABI wrapper");
      for (const auto &brick : call["bricks"].items()) bricks.insert(brick.text());
      const auto runtime = descriptor["runtime"];
      stage_runtime(root, staged / name, runtime, total_bytes);
      runtimes.push(runtime);
      emitted.push(object({{"slot", Json::number(slot)}, {"logical_id", s(logical)}, {"binding", raw["id"]},
          {"emission_sha256", s(binding_admission::file_pin(work / "emission.json"))}, {"runtime", runtime}}));
    }
    execution.push(object({{"runtime", Json::number(slot)}, {"inputs", step["inputs"]},
        {"output_interval", step["output_interval"]}, {"signature", descriptor["signature"]}}));
  }
  check(!shared_plan.null() && !plan["result"].null(), "Cannot emit an empty scalar composition");
  auto all_bricks = Json::array();
  for (const auto &brick : bricks) all_bricks.push(s(brick));
  shared_plan.set("bricks", all_bricks);
  auto literals = plan["literals"];
  if (literals.null()) {
    literals = Json::array();
    literals.push(plan["literal"]["value"]);
  }
  const auto execution_plan = object({{"operands", goal["operands"]}, {"steps", execution},
                                      {"literals", literals}, {"result", plan["result"]}});
  auto link = object({{"schema", s("unllm.standard-composition-link/1")}, {"catalog_sha256", s(pin)},
      {"composition_sha256", s(digest(plan))}, {"calls", emitted}, {"execution_plan", execution_plan},
      {"abi", s("unllm_standard_file_1")}, {"validator_sha256", s(V5_STANDARD_TRANSPORT_SHA256)},
      {"sql_validator_sha256", s(V5_STANDARD_SQL_SHA256)}});
  save(directory / "emission.json", canonical(link) + "\n");
  check(sha256(standard_program_validation_source) == V5_STANDARD_TRANSPORT_SHA256,
        "Embedded standard validator differs from its build pin");
  save(directory / validation, standard_program_validation_source);
  write_sql_validator(directory);
  save(directory / "signed_bitwise_runtime.h", signed_bitwise_runtime_source);
  compile(root / "bundle", directory, shared_plan, driver({}, runtimes, {}, nullptr, false, execution_plan),
          {"Qt6Core", "jsoncpp"}, {"-DUNLLM_REQUIRE_DISTINCT_IO", "-DUNLLM_SQL_FILE_RUNTIME",
                                    "-DUNLLM_SIGNED_BITWISE_COMPOSITION", "-ldl"});
  link.set("program_sha256", s(binding_admission::file_pin(directory / "program")));
  save(directory / "runtime-link.json", canonical(link) + "\n");
  return 0;
}
} // namespace

int build_standard_program(const fs::path &root, const std::string &pin, const Json &goal, const fs::path &directory,
                           const fs::path &tools, bool development, std::string_view reviewed_identity) {
  check(fs::create_directory(directory), "Standard program build needs a fresh directory");
  const auto decision = resolve_standard_program(root, pin, goal, development);
  save(directory / "decision.json", canonical(decision) + "\n");
  if (decision["status"].text() != "selected") return 2;
  check(reviewed_identity.empty() || decision["selected"]["qualified"]["logical_id"].text() == reviewed_identity,
        "Ordinary planner did not select the reviewed binding");
  verify_bundle(root, pin);
  if (!decision["composition"].null())
    return build_composition(root, pin, goal, decision["composition"], directory, tools);
  const auto wire = conversion_wire(goal);
  const auto raw = decision["selected"]["raw"], runtime = decision["selected"]["descriptor"]["runtime"];
  std::uintmax_t total_bytes = 0;
  stage_runtime(root, directory / "runtime", runtime, total_bytes);
  const auto plan = emit_exact_service(root, tools, directory, raw, wire);
  // The producer's pinned header belongs to its historical evidence. Use the
  // consumer's own validator in the emitted driver, as in signature admission.
  check(sha256(standard_program_validation_source) == V5_STANDARD_TRANSPORT_SHA256,
        "Embedded standard validator differs from its build pin");
  save(directory / validation, standard_program_validation_source);
  Args packages{"Qt6Core"};
  std::vector<std::string> flags{"-DUNLLM_REQUIRE_DISTINCT_IO", "-ldl"};
  auto link = object({{"schema", s("unllm.standard-program-link/1")},
      {"catalog_sha256", s(pin)}, {"binding", raw["id"]}, {"runtime", runtime}, {"abi", s("unllm_standard_file_1")},
      {"catalog_transport_sha256", s(catalog_transport_sha256)}, {"validator_sha256", s(V5_STANDARD_TRANSPORT_SHA256)}});
  const auto stream=decision["stream_plan"];
  const auto signature=stream.null() ? goal["signature"] : goal["predicate"]["signature"];
  if (!stream.null()) {
    flags.push_back(stream["element_lift"].text()=="singleton_list" ? "-DUNLLM_ORDERED_FILTER=2" :
                                                                    "-DUNLLM_ORDERED_FILTER=1");
    flags.push_back(stream["result"].text()=="integer" ? "-DUNLLM_FILTER_COUNT=1" : "-DUNLLM_FILTER_COUNT=0");
    link.set("stream_plan",stream);
  }
  if (signature["schema"].text() == sql::schema) {
    write_sql_validator(directory);
    packages.push_back("jsoncpp");
    flags.push_back("-DUNLLM_SQL_FILE_RUNTIME");
    link.set("sql_validator_sha256", s(V5_STANDARD_SQL_SHA256));
  }
  if (wire) {
    flags.insert(flags.end(), {"-DUNLLM_RAW_FILE_RUNTIME",
        "-DUNLLM_RAW_INPUT_BYTES=" + std::to_string(wire->input_bytes),
        "-DUNLLM_RAW_OUTPUT_BYTES=" + std::to_string(wire->output_bytes)});
    link.set("file_wire", decision["selected"]["file_wire"]);
  }
  const auto profile = decision["selected"]["execution_profile"];
  if (!profile.null()) link.set("execution_profile", profile);
  const auto input_projection = decision["selected"]["input_projection"];
  if (!input_projection.null()) link.set("input_projection", input_projection);
  compile(root / "bundle", directory, plan, driver(signature, runtime, profile, wire, !input_projection.null()),
          packages, flags);
  link.set("program_sha256", s(binding_admission::file_pin(directory / "program")));
  save(directory / "runtime-link.json", canonical(link) + "\n");
  return 0;
}
} // namespace v5
