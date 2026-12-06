#include "standard_program_evidence.h"
#include "bulk_acceptance.h"
#include <QCryptographicHash>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cctype>
#include <regex>
#include <sstream>
#ifdef V5_HAVE_MINER_REFERENCE_ENCODER
#include <json/json.h>
#endif

namespace v5 {
using Data = unllm::native::Json;
namespace {
using namespace bulk_acceptance;

unsigned pins(const Data &value, unsigned depth = 0) {
  check(depth <= 8, "Standard reference provenance exceeds its nesting bound");
  if (value.contains("path") && value.contains("sha256")) {
    // Signed distribution archives can be larger than a contract member.
    const fs::path path = required_text(value, "path");
    const auto sha = required_text(value, "sha256");
    check(path.is_absolute() && is_pin(sha) && fs::is_regular_file(path) &&
              fs::file_size(path) <= 128 * 1024 * 1024 &&
              run({"/usr/bin/sha256sum", "--", path}).starts_with(sha + "  "), "Crossed standard reference provenance pin");
    return 1;
  }
  unsigned count = 0;
  for (const auto &entry : value.items()) count += pins(entry, depth + 1);
  for (const auto &[_, entry] : value.members()) count += pins(entry, depth + 1);
  return count;
}

std::string archive_read(const fs::path &path, const std::string &member) {
  const fs::path relative(member);
  check(!relative.empty() && !relative.is_absolute() && relative.lexically_normal() == relative &&
            *relative.begin() != ".." && member.find('\0') == member.npos, "Invalid standard archive member");
  return run({"/usr/bin/bsdtar", "-xOf", path, "--", member});
}

std::string archive_digest(const fs::path &path, const std::string &wanted) {
  std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
  check(reader && archive_read_support_filter_zstd(reader.get()) == ARCHIVE_OK &&
            archive_read_support_format_tar(reader.get()) == ARCHIVE_OK &&
            archive_read_open_filename(reader.get(), path.c_str(), 65536) == ARCHIVE_OK,
        "Cannot open signed standard binary archive");
  archive_entry *entry = nullptr;
  QCryptographicHash hash(QCryptographicHash::Sha256);
  bool found = false;
  int status;
  while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
    std::string name = archive_entry_pathname(entry);
    if (name.starts_with("./")) name.erase(0, 2);
    if (name != wanted) continue;
    const auto size = archive_entry_size(entry);
    check(!found && archive_entry_filetype(entry) == AE_IFREG && !archive_entry_hardlink(entry) &&
              size > 0 && size <= 128 * 1024 * 1024, "Signed archive member is ambiguous or outside the read bound");
    std::array<char, 65536> buffer;
    la_int64_t bytes = 0;
    while (bytes < size) {
      const auto read = archive_read_data(reader.get(), buffer.data(), buffer.size());
      check(read > 0 && bytes + read <= size, "Signed archive member ended outside its declared size");
      hash.addData(QByteArrayView(buffer.data(), read));
      bytes += read;
    }
    found = true;
  }
  check(status == ARCHIVE_EOF && found, "Cannot find the verified member in the signed archive");
  return hash.result().toHex().toStdString();
}

fs::path verify_release(const Data &source) {
  const auto package = absolute_file(source["binary"]["artifact"]);
  const auto status = run({"/usr/bin/gpgv", "--keyring", absolute_file(source["keyring"]), "--status-fd", "1",
      absolute_file(source["signature"]), package});
  check(status.find("[GNUPG:] VALIDSIG " + required_text(source, "signer") + " ") != status.npos,
        "Standard provider or oracle signature differs");
  return package;
}

#ifdef V5_HAVE_MINER_REFERENCE_ENCODER
void encode_reference(const ::Json::Value &value, const ::Json::StreamWriterBuilder &writer, std::string &out) {
  if (!value.isArray() && !value.isObject()) {
    out += ::Json::writeString(writer, value);
    return;
  }
  out += value.isArray() ? '[' : '{';
  bool first = true;
  for (auto it = value.begin(); it != value.end(); ++it) {
    if (!first) out += ", ";
    first = false;
    if (value.isObject()) out += ::Json::writeString(writer, it.key()) + ": ";
    encode_reference(*it, writer, out);
  }
  out += value.isArray() ? ']' : '}';
}
#endif

std::string producer_reference_digest(const Data &declaration) {
#ifdef V5_HAVE_MINER_REFERENCE_ENCODER
  ::Json::Value record;
  ::Json::CharReaderBuilder reader;
  std::istringstream input(declaration.dump());
  check(::Json::parseFromStream(reader, input, &record, nullptr), "Cannot encode the producer declaration");
  ::Json::StreamWriterBuilder writer;
  writer["indentation"] = "";
  writer["emitUTF8"] = true;
  writer["commentStyle"] = "None";
  std::string encoded;
  encode_reference(record, writer, encoded);
  return sha256(encoded);
#else
  (void)declaration;
  throw std::runtime_error("JsonCpp is required for the producer declaration encoding");
#endif
}

void read_independent_observations(StandardProgramEvidence &evidence) {
  const auto &census = evidence.census;
  const auto requests = document(census["requests"]), batches = census["oracle_batches"];
  check(requests.is_array() && requests.size() <= 4500 && equal(census["counts"]["oracle_attempts"], n(requests.size())) &&
            batches.is_array() && batches.size() <= 25 && census["suite"]["read_as_data"].flag(),
        "Standard independent ledger is outside the reviewed bound");
  for (const auto &request : requests.items()) {
    auto token = Data::array();
    for (const auto &value : {s("unllm.standard-source-derived-case/1"), census["provider"]["archive"]["artifact"]["sha256"],
                              request["name"], request["arguments"]}) token.push(value);
    const auto id = required_text(request, "id");
    check(request["arguments"].is_array() && producer_reference_digest(token) == id &&
              evidence.requests.emplace(id, request).second, "Standard independent request identity crosses its inputs");
  }
  for (const auto &batch : batches.items()) {
    (void)absolute_file(batch["program"]);
    std::istringstream lines(read_file(absolute_file(batch["responses"]), 3 * 1024 * 1024));
    std::size_t count = 0;
    for (std::string line; std::getline(lines, line); ++count) {
      const auto response = Data::parse(line);
      const auto id = required_text(response, "id");
      check(evidence.requests.contains(id) && response["status"].is_string() &&
                evidence.responses.emplace(id, response).second, "Standard independent response crosses its request");
    }
    check(count <= 180 && equal(batch["attempts"], n(count)), "Standard independent batch count differs");
  }
  check(evidence.responses.size() == evidence.requests.size(), "Standard independent response ledger is incomplete");
}
} // namespace

StandardProgramEvidence read_standard_program_evidence(const Data &source, bool development) {
  using namespace bulk_acceptance;
  StandardProgramEvidence evidence{source, document(source["reference"]), {}, {}, {}, {}, {}, development};
  const auto &census = evidence.census;
  check(census["schema"].text() == "unllm.standard-program-reference/1" && census["declarations"].is_array() &&
            census["declarations"].size() <= 4096 && !census["illustrative"].flag(), "Unknown standard reference inventory");
  if (!development) {
    check(census["transport"].text() == "unllm_standard_file_1" &&
              equal(census["counts"]["target_attempts"], n(0)), "Standard reference must be independent of target runs");
    for (const auto *field : {"provider", "oracle", "suite"})
      check(census[field].is_object() && pins(census[field]) > 0,
            "Standard reference lacks pinned " + std::string(field) + " evidence");
    (void)verify_release(census["provider"]);
    const auto oracle = census["oracle"];
    Data chosen;
    for (const auto &decision : oracle["decisions"].items()) {
      if (!decision["disposition"].text().starts_with("selected_independent_")) continue;
      check(chosen.null(), "Ambiguous independent standard runtime");
      chosen = decision["release"];
    }
    const auto signed_oracle = verify_release(chosen);
    check(chosen["binary"]["artifact"]["sha256"].text() != census["provider"]["binary"]["artifact"]["sha256"].text() &&
              archive_digest(signed_oracle, required_text(oracle, "executable_member")) ==
                  required_text(oracle["executable"], "sha256") &&
              archive_digest(signed_oracle, required_text(oracle, "image_member")) ==
                  required_text(oracle["image"], "sha256"), "Independent standard runtime crosses its signed package");
    if (census["source_inference"].is_object()) read_independent_observations(evidence);
  }
  if (source["parts"].null()) {
    if (!source["native_build"].null()) {
      const auto build = document(source["native_build"]);
      check(build["schema"].text() == "unllm.standard-native-build/1" && equal(build["reference"], source["reference"]),
            "Standard build plan crosses its reference");
    }
    return evidence;
  }
  evidence.native_parts = document(source["parts"]);
  const auto build = document(source["native_build"]);
  const auto &parts = evidence.native_parts;
  check(parts["schema"].text() == "unllm.standard-native-parts/1" && build["schema"].text() == "unllm.standard-native-build/1" &&
            equal(parts["reference"], source["reference"]) && equal(build["reference"], source["reference"]) &&
            equal(parts["plan_sha256"], source["native_build"]["sha256"]) && equal(parts["package"], build["package"]) &&
            equal(parts["source"], build["source"]) && equal(parts["candidate_executions"], n(0)) &&
            parts["declarations"].is_array() && parts["declarations"].size() <= 4096,
        "Standard native kit crosses its build plan or reference");
  const auto package = absolute_file(parts["package"]), archive = absolute_file(parts["source"]);
  const auto keyring = absolute_file(build["keyring"]), signature = absolute_file(build["signature"]);
  const auto signer = run({"/usr/bin/gpgv", "--keyring", keyring, "--status-fd", "1", signature, package});
  const auto marker = std::string("[GNUPG:] VALIDSIG ");
  const auto status = signer.find(marker);
  check(status != signer.npos && parts["signer_receipt"].text().find(signer.substr(status, marker.size() + 40)) != signer.npos,
        "Standard native kit crosses the signed package identity");
  const auto recipe = read_file(absolute_file(build["recipe"]));
  const auto checksum = run({"/usr/bin/b2sum", "--", archive}).substr(0, 128);
  check(recipe.find("'" + checksum + "'") != recipe.npos &&
            archive_read(package, ".BUILDINFO").find("\npkgbuild_sha256sum = " + build["recipe"]["sha256"].text() + "\n") != recipe.npos,
        "Standard source crosses the signed package recipe");
  const auto runtime = absolute_file(parts["runtime"]);
  check(archive_digest(package, "usr/lib/" + runtime.filename().string()) == parts["runtime"]["sha256"].text(),
        "Standard runtime bytes differ from the signed package");
  const auto soname = required_text(parts, "soname");
  check(std::regex_match(soname, std::regex("libecl\\.so\\.[0-9.]+")) &&
            run({"/usr/bin/readelf", "-dW", runtime}).find("Library soname: [" + soname + "]") != std::string::npos,
        "Standard runtime soname differs");
  const auto member = required_text(parts, "registry_member");
  const auto registry = archive_read(archive, member);
  check(member.ends_with("/src/c/symbols_list.h") && sha256(registry) == parts["registry_sha256"].text(),
        "Standard registration source differs");
  std::istringstream lines(registry);
  for (std::string line; std::getline(lines, line);) evidence.registry.push_back(std::move(line));
  for (const auto &part : parts["declarations"].items())
    if (part["disposition"].text() == "linked_native_component")
      check(evidence.linked.emplace(required_text(part, "name"), part).second, "Repeated standard native component");
  return evidence;
}

Data verify_standard_program_part(const StandardProgramEvidence &evidence, const Data &declaration) {
  using namespace bulk_acceptance;
  const auto name = required_text(declaration, "name");
  const auto found = evidence.linked.find(name);
  if (found == evidence.linked.end()) return {};
  const auto part = found->second, scope = declaration["registration"], manifest = evidence.native_parts;
  const auto lines = scope["line"].integer();
  const auto symbol = required_text(scope, "symbol");
  const auto member = required_text(scope, "member"), registry = required_text(manifest, "registry_member");
  check((member == registry || registry.ends_with("/" + member)) &&
            equal(scope["sha256"], manifest["registry_sha256"]) && equal(scope["line"], part["line"]) &&
            equal(scope["symbol"], part["symbol"]) && equal(declaration["operation_group"], part["reference_group"]) &&
            producer_reference_digest(declaration) == part["reference_sha256"].text() &&
            equal(part["library"]["sha256"], manifest["runtime"]["sha256"]) && lines > 0 &&
            static_cast<std::size_t>(lines) <= evidence.registry.size() && part["arity"].is_integer(),
        "Standard component crosses the declared source, domain or library");
  static const std::regex pattern(
      R"regex(^\{"([^"]+)" ECL_FUN\("(cl_[A-Za-z0-9_]+)", (?:ECL_NAME\()?([A-Za-z0-9_]+)\)?, (-?[0-9]+)\) ECL_VAR\(CL_ORDINARY,)regex");
  std::smatch match;
  check(std::regex_search(evidence.registry[lines - 1], match, pattern) && match[1].str() == name &&
            match[2].str() == symbol && match[3].str() == symbol && std::stoi(match[4].str()) == part["arity"].integer() &&
            part["arity"].integer() >= -13 && part["arity"].integer() <= 12,
        "Standard native signature disagrees with the signed declaration");
  const auto service = absolute_file(part["service"]), library = absolute_file(part["library"]);
  const auto soname = required_text(manifest, "soname");
  check(service.parent_path() == library.parent_path() && service.filename() == "part.so" && library.filename() == soname,
        "Standard service does not retain its reviewed runtime closure");
  const auto dynamic = run({"/usr/bin/readelf", "-dW", service});
  const auto imports = run({"/usr/bin/nm", "-D", "--undefined-only", service});
  const auto exports = run({"/usr/bin/nm", "-D", "--defined-only", service});
  check(dynamic.find("Library runpath: [$ORIGIN]") != dynamic.npos &&
            dynamic.find("Shared library: [" + soname + "]") != dynamic.npos &&
            imports.find(" " + symbol + "\n") != imports.npos && exports.find(" unllm_standard_file_1\n") != exports.npos,
        "Standard service lacks the native callable or pinned file ABI");
  return part;
}

Data verify_standard_predicate_scope(const StandardProgramEvidence &evidence, const Data &declaration, const Data &part) {
  using namespace bulk_acceptance;
  const auto proof = declaration["implementation"], registration = declaration["registration"];
  const auto group = required_text(declaration, "operation_group");
  check(!evidence.development && evidence.census["source_inference"].is_object() &&
            !part.null() && part["arity"].integer() == 1 &&
            proof["status"].text() == "bounded_source_closure" && proof["predicate_shape"].flag() &&
            proof["closure"].size() == 1 && proof["standard_documents"].size() == 1,
        "Standard operation lacks a bounded signed predicate definition");
  const auto definition = proof["closure"].at(0), doc = proof["standard_documents"].at(0), types = proof["abi_primitives"];
  const auto symbol = required_text(registration, "symbol");
  check(equal(definition["symbol"], registration["symbol"]) && definition["parameters"].size() == 1 &&
            definition["value_fields"].is_array() && definition["value_fields"].size() == 0 &&
            equal(doc, declaration["meaning"]["standard_document"]) &&
            is_pin(proof["normalized_closure_sha256"].text()) && types.is_object() && types.size() <= 16,
        "Standard predicate source, domain or documentation crossed");
  const auto prefix = required_text(evidence.census["provider"], "archive_root") + "/";
  const auto archive = absolute_file(evidence.native_parts["source"]);
  const auto locate = [&](const Data &where) {
    const auto bytes = archive_read(archive, prefix + required_text(where, "member"));
    const auto line = where["line"].integer();
    check(line > 0 && line <= 100000 && sha256(bytes) == required_text(where, "sha256"),
          "Standard predicate location crosses the signed archive member");
    std::size_t offset = 0;
    for (auto n = 1; n < line; ++n) {
      offset = bytes.find('\n', offset);
      check(offset != bytes.npos, "Standard predicate location crosses the signed source line");
      ++offset;
    }
    return bytes.substr(offset, 4096);
  };
  const auto documented = required_text(doc, "signed_declaration"), anchor = required_text(doc, "standard_document");
  check(locate(doc["entry"]).starts_with(documented) && documented.find(" " + symbol + "(") != documented.npos &&
            documented.find("@clhs{" + anchor + ",") != documented.npos,
        "Signed standard documentation does not identify this predicate");
  const auto parameter = definition["parameters"].at(0).text(), source = locate(definition);
  const auto prototype = symbol + "(cl_object " + parameter + ")\n{";
  const auto end = source.find("\n}");
  check(std::regex_match(parameter, std::regex("[A-Za-z_][A-Za-z_0-9]*")) &&
            source.starts_with(prototype) && end != source.npos, "Unsupported signed predicate definition shape");
  auto body = source.substr(prototype.size(), end - prototype.size());
  std::erase_if(body, [](unsigned char ch) { return std::isspace(ch); });
  const auto enum_read = "cl_typet=ecl_t_of(" + parameter + ");";
  const bool reads_enum = body.starts_with(enum_read);
  if (reads_enum) body.erase(0, enum_read.size());
  constexpr std::string_view start{"@(return("}, finish{"?ECL_T:ECL_NIL));"};
  check(body.starts_with(start) && body.ends_with(finish) && body.size() > start.size() + finish.size(),
        "Signed standard definition has an unsupported return or effect");
  const auto expression = body.substr(start.size(), body.size() - start.size() - finish.size());
  static const std::set<std::string> type_reads{"Null", "CONSP", "ECL_SYMBOLP", "ECL_ATOM", "ECL_COMPLEXP",
      "ECL_CHARACTERP", "ECL_NUMBER_TYPE_P", "ECL_REAL_TYPE_P", "ECL_STRINGP", "ECL_ARRAYP", "ECL_VECTORP",
      "ECL_BIT_VECTOR_P", "ECL_BASE_STRING_P", "ECL_BASE_CHAR_P", "ECL_FIXNUMP", "ecl_t_of"};
  std::set<std::string> used;
  if (reads_enum) used.insert("ecl_t_of");
  const std::regex atom(reads_enum ? "([A-Za-z_][A-Za-z_0-9]*)\\(t\\)|t==t_[a-z0-9_]+" :
      "([A-Za-z_][A-Za-z_0-9]*)\\(" + parameter + "\\)");
  const auto &condition = expression;
  bool needs_operand = true;
  int depth = 0;
  for (auto cursor = condition.cbegin(); cursor != condition.cend();) {
    std::match_results<std::string::const_iterator> token;
    if (needs_operand && std::regex_search(cursor, condition.cend(), token, atom, std::regex_constants::match_continuous)) {
      if (token[1].matched) used.insert(token[1].str());
      cursor += token.length();
      needs_operand = false;
    } else if (needs_operand && *cursor == '(') {
      ++depth;
      ++cursor;
    } else if (needs_operand && *cursor == '!') {
      ++cursor;
    } else if (!needs_operand && *cursor == ')' && depth > 0) {
      --depth;
      ++cursor;
    } else if (!needs_operand && condition.cend() - cursor >= 2 &&
               ((*cursor == '|' && cursor[1] == '|') || (*cursor == '&' && cursor[1] == '&'))) {
      cursor += 2;
      needs_operand = true;
    } else throw std::runtime_error("Signed standard predicate has an unsupported condition");
  }
  check(!needs_operand && depth == 0 && !used.empty() && used.size() == types.size(),
        "Signed standard predicate has an incomplete type-read proof");
  for (const auto &primitive : used) {
    const auto proof = types[primitive];
    check(type_reads.contains(primitive) && proof["role"].text() == "type_read",
          "Signed standard predicate has an unproved type read");
    const auto location = locate(proof["declaration"]);
    check(location.substr(0, location.find('\n')).find(primitive) != std::string::npos,
          "Signed standard predicate has an unproved type read");
  }
  const auto signature = Data::parse(R"json({"arguments":[["nil","truth","text","number","integer","list","vector","bits","char","symbol","keyword","pair","ratio","complex"]],
    "values":[["nil","truth"]],"required":1,"nonzero_arguments":[],"input_limits":{"numeric_magnitude":4096,
      "sequence_length":128,"tree_nodes":512,"depth":14,"text_bytes":1024,"id_bytes":96,"tagged_integers":false}})json");
  const auto suite = evidence.census["suite"];
  const auto project = fs::path(required_text(suite, "upstream")).stem().string();
  const auto revision = required_text(suite, "revision");
  check(std::regex_match(project, std::regex("[A-Za-z0-9_-]+")) &&
            std::regex_match(revision, std::regex("[a-f0-9]{40}")), "Invalid independent suite archive identity");
  std::map<std::string, std::pair<std::string, std::size_t>> sites;
  std::set<std::string> witness_ids, results;
  for (const auto &trial : declaration["cases"].items()) {
    const auto id = required_text(trial, "id"), origin = required_text(trial, "origin");
    const auto expected = trial["values"];
    check(witness_ids.insert(id).second && evidence.requests.contains(id) && evidence.responses.contains(id),
          "Standard predicate witness lacks its unique independent ledger row");
    const auto &request = evidence.requests.at(id), &response = evidence.responses.at(id);
    const auto location = trial["source"];
    check(equal(request["name"], declaration["name"]) && equal(request["arguments"], trial["arguments"]) &&
              equal(request["source"], location) && equal(request["origin"], trial["origin"]) &&
              equal(request["derivation"], trial["derivation"]) &&
              response["status"].text() == "observed" && equal(response["values"], expected) &&
              (origin == "sbcl_variation" || equal(request["expected"], expected)),
          "Standard predicate witness crosses its independent observation or suite assertion");
    const auto member = required_text(location, "member");
    if (!sites.contains(member)) {
      const auto bytes = archive_read(absolute_file(suite["archive"]["artifact"]), project + "-" + revision + "/" + member);
      sites.emplace(member, std::pair{sha256(bytes), 1 + std::ranges::count(bytes, '\n')});
    }
    check(sites.at(member).first == location["sha256"].text() && location["line"].integer() > 0 &&
              static_cast<std::size_t>(location["line"].integer()) <= sites.at(member).second,
          "Standard predicate witness crosses its independent suite member");
    results.insert(canonical(expected));
  }
  check(results == std::set<std::string>{"[null]", "[true]"}, "Standard predicate lacks both observed truth values");
  auto effect = group;
  for (auto &ch : effect)
    if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
  auto job_input = Data::array();
  for (const auto &value : {declaration["operation_group"], registration, signature}) job_input.push(value);
  const auto job = "family-bulk-" + producer_reference_digest(job_input).substr(0, 24);
  const auto soname = required_text(evidence.native_parts, "soname");
  const auto runtime = object({{"entry", s("part.so")}, {"files", object({{"part.so", part["service"]["sha256"]},
      {soname, part["library"]["sha256"]}})}});
  const auto scope = object({{"operation", declaration["meaning"]["standard_name"]}, {"standard_anchor", s(anchor)},
      {"standard_sha256", doc["entry"]["sha256"]}, {"signature", signature},
      {"effects", Data::parse("[\"bounded_value_only\"]")}, {"runtime", runtime}});
  return object({{"job", s(job)}, {"effect", s("mined_standard_" + effect)}, {"standard_program", scope},
      {"independent_witnesses", n(witness_ids.size())},
      {"declaration", object({{"symbol", s(symbol)}, {"member", s(prefix + definition["member"].text())},
          {"line", definition["line"]}, {"member_sha256", definition["sha256"]}, {"candidate_id", declaration["operation_group"]}})},
      {"source_claim", object({{"definition", definition}, {"standard", doc}, {"closure", proof["normalized_closure_sha256"]},
          {"type_reads", types}})},
      {"input_domain", object({{"kind", s("bounded_source_type_predicate")}, {"consumer_signature", signature},
          {"source", definition}, {"typed_reference_kind", declaration["domain"]["kind"]}})}});
}
} // namespace v5
