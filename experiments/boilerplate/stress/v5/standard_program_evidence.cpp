#include "standard_program_evidence.h"
#include "bulk_acceptance.h"
#include <QCryptographicHash>
#include <archive.h>
#include <archive_entry.h>
#include <array>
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
} // namespace

StandardProgramEvidence read_standard_program_evidence(const Data &source, bool development) {
  using namespace bulk_acceptance;
  StandardProgramEvidence evidence{source, document(source["reference"]), {}, {}, {}, development};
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
} // namespace v5
