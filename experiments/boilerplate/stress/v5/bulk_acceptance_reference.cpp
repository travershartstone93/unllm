#include "bulk_acceptance.h"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cctype>

namespace v5::bulk_acceptance {
namespace {
Json array(std::initializer_list<Json> rows) {
  auto result = Json::array();
  for (const auto &row : rows) result.push(row);
  return result;
}

using ArchiveMembers = std::map<std::string, std::pair<std::string, std::size_t>>;

const ArchiveMembers &archive_members(const Json &source, const Json &discovery) {
  static std::map<std::string, ArchiveMembers> cache;
  const auto ref = source["archive"];
  const fs::path path = required_text(ref, "path");
  const auto pin = required_text(ref, "sha256");
  const auto inventory = required_text(source["discovery"], "sha256");
  if (const auto found = cache.find(pin + inventory); found != cache.end()) return found->second;
  check(path.is_absolute() && fs::is_regular_file(path) && fs::file_size(path) <= 512 * 1024 * 1024 &&
            run({"/usr/bin/sha256sum", "--", path}).starts_with(pin + "  "),
        "Source archive bytes differ from the frozen input");
  std::set<std::string> wanted;
  for (const auto &row : discovery["declarations"].items()) {
    if (row["pending_reason"].is_string()) continue;
    for (const auto *name : {"closure", "semantic_evidence"})
      for (const auto &part : row[name].items()) wanted.insert(required_text(part, "member"));
    const auto domain_source = row["input_domain"]["source"];
    if (domain_source["member"].is_string()) wanted.insert(domain_source["member"].text());
  }
  check(wanted.size() <= 8192, "Source evidence exceeds the archive-member bound");
  ArchiveMembers result;
  std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
  check(reader && archive_read_support_filter_gzip(reader.get()) == ARCHIVE_OK &&
            archive_read_support_filter_xz(reader.get()) == ARCHIVE_OK &&
            archive_read_support_filter_zstd(reader.get()) == ARCHIVE_OK &&
            archive_read_support_format_tar(reader.get()) == ARCHIVE_OK &&
            archive_read_open_filename(reader.get(), path.c_str(), 65536) == ARCHIVE_OK,
        "Cannot open pinned program archive");
  archive_entry *entry = nullptr;
  std::size_t total = 0;
  int status;
  while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
    std::string name = archive_entry_pathname(entry);
    if (name.starts_with("./")) name.erase(0, 2);
    if (!wanted.contains(name)) continue;
    const auto size = archive_entry_size(entry);
    check(size >= 0 && size <= 512 * 1024 && archive_entry_filetype(entry) == AE_IFREG &&
              !archive_entry_hardlink(entry) && !result.contains(name) &&
              total + size <= 32 * 1024 * 1024, "Archive evidence member is unbounded or ambiguous");
    std::string content(size, '\0');
    for (std::size_t read = 0; read < content.size();) {
      const auto got = archive_read_data(reader.get(), content.data() + read, content.size() - read);
      check(got > 0, "Incomplete archived evidence member");
      read += got;
    }
    total += size;
    result.emplace(name, std::pair{sha256(content), 1 + std::ranges::count(content, '\n')});
  }
  check(status == ARCHIVE_EOF, "Archive readback stopped before EOF");
  return cache.emplace(pin + inventory, std::move(result)).first->second;
}

void check_location(const ArchiveMembers &archive, const Json &location, bool line) {
  const auto it = archive.find(required_text(location, "member"));
  const auto offset = location["line"].integer();
  check(it != archive.end() && it->second.first == required_text(location, "sha256") &&
            (!line || (offset > 0 && equal(n(offset), location["line"]) &&
                       static_cast<std::size_t>(offset) <= it->second.second)),
        "Source evidence locator does not match the archive member");
}

bool domain_accepts(const Json &domain, const std::string &hex, const std::string &bytes) {
  if (bytes.size() > static_cast<std::size_t>(domain["maximum_bytes"].integer())) return false;
  if (domain["kind"].text() == "octets") return true;
  if (domain["kind"].text() == "ascii")
    return std::ranges::all_of(bytes, [](unsigned char value) { return value < 128; });
  return std::ranges::any_of(domain["values"].items(), [&](const Json &value) { return value.text() == hex; });
}

Json stdlib_request(const Json &row) {
  const auto sequence = row["args"].at(0)["kind"].text() == "receiver";
  auto args = Json::array(), storage = Json::array(), observe = Json::array(), expected = Json::array();
  for (const auto &field : row["expected"].items()) {
    auto projection = Json::object();
    for (const auto &[key, value] : field.members())
      if (key != "expected" && key != "expected_line" && key != "assertion_line") projection.set(key, value);
    observe.push(projection);
    const auto kind = required_text(field, "kind");
    expected.push(kind == "bool" || kind == "container_empty" ? b(field["expected"].integer() != 0) : field["expected"]);
  }
  for (const auto &slot : row["buffers"].items()) storage.push(slot["initial"]);
  const auto generation = sequence ? row["buffers"].at(0)["source_generation"] : n(0);
  for (const auto &arg : row["args"].items()) {
    const auto kind = required_text(arg, "kind");
    if (kind == "receiver") continue;
    if (kind == "iterator") {
      if (sequence) check(equal(arg["source_generation"], generation), "Crossed independent iterator generation");
      args.push(sequence ? array({arg["buffer"], generation, arg["offset"]}) : array({arg["buffer"], arg["offset"]}));
    } else {
      check(kind == "int", "Unsupported historical reference argument: " + kind);
      args.push(arg["value"]);
    }
  }
  if (!sequence)
    return object({{"input", object({{"args", args}, {"storage", storage}, {"observe", observe}})}, {"expected", expected}});
  const auto step = object({{"receiver", n(0)}, {"generation", generation}, {"args", args}, {"observe", observe}});
  const auto input = object({{"receiver", n(0)}, {"generation", generation}, {"initial", storage.at(0)}, {"steps", array({step})}});
  return object({{"input", input}, {"expected", array({object({{"receiver", n(0)},
      {"generation", n(generation.integer() + 1)}, {"values", expected}})})}});
}
} // namespace

Reference stdlib_reference(const Json &candidate, const Json &tests, const Json &policy) {
  const auto profile = tests["profiles"][required_text(candidate, "profile_id")];
  const auto group = required_text(profile, "operation");
  check(group == candidate["profile"]["meaning"].text() &&
            profile["symbol"].text() == candidate["declaration"]["symbol"].text() &&
            profile["cases"].is_array(), "Crossed independent standard-library profile");
  const auto reference = index(profile["cases"], "case_id");
  auto inputs = Json::array(), expected = Json::array();
  std::set<std::string> seen;
  for (const auto &selected : candidate["native_cases"].items()) {
    const auto id = required_text(selected, "case_id");
    const auto match = reference.find(id);
    check(seen.insert(id).second && match != reference.end() && equal(match->second, selected) &&
              selected["proof"]["expected_origin"].text() == "signed_source_assertion",
          "Historical typed case differs from independent source");
    const auto sample = stdlib_request(match->second);
    inputs.push(sample["input"]);
    expected.push(sample["expected"]);
  }
  check(seen.size() >= 2 && seen.size() <= 64, "Historical control needs 2 to 64 independent probes");
  auto cases = array({object({{"input_bytes", s(canonical(inputs))}, {"expected", expected},
                              {"witnesses", n(seen.size())}})});
  return {cases, policy["stdlib_reference"], group, "public_api"};
}

Reference source_reference(const Json &candidate, const Json &plan) {
  const auto source = binding_admission::exact_row(plan["sources"], "package", required_text(candidate, "family"));
  check(equal(candidate["source"], source), "Selected program source differs from frozen plan");
  const auto discovery = document(source["discovery"]);
  check(discovery["schema"].text() == "unllm.program-source-discovery/1" &&
            discovery["source_archive_sha256"].text() == source["archive"]["sha256"].text(),
        "Program inventory crosses the frozen source archive");
  const auto declaration = candidate["declaration"];
  Json match;
  for (const auto &row : discovery["declarations"].items()) {
    const auto entry = row["entry"];
    if (!equal(entry["member"], declaration["member"]) || !equal(entry["symbol"], declaration["symbol"]) ||
        !equal(entry["line"], declaration["line"])) continue;
    check(match.null(), "Ambiguous frozen source declaration");
    match = row;
  }
  const auto material = candidate["materialized"], rule = match["reference"];
  const auto group = required_text(match["semantics"], "operation");
  check(!match.null() && !match["pending_reason"].is_string() &&
            match["abi"].text() == candidate["profile"]["abi"].text() && equal(match["semantics"], candidate["semantics"]) &&
            equal(match["closure"], material["original_members"]) && equal(match["semantic_evidence"], material["semantic_evidence"]) &&
            equal(rule["source"], material["reference"]) && equal(rule["origin"], material["reference_origin"]) &&
            sha256(required_text(material, "text")) == material["sha256"].text() &&
            group == candidate["profile"]["meaning"].text() &&
            equal(candidate["profile"]["from"], match["semantics"]["input_mime"]) &&
            equal(declaration["archive_sha256"], source["archive"]["sha256"]),
        "Program case/effect/closure differs from the frozen declaration");
  check(rule["origin"].text() == "independent_implementation" || rule["origin"].text() == "normative_test_corpus",
        "Program has no independent reference");
  const auto oracle = document(rule["source"]);
  check(oracle["schema"].text() == "unllm.program-independent-cases/1" &&
            equal(oracle["origin"], rule["origin"]) && equal(oracle["operations"][group], rule["cases"]),
        "Program expected bytes do not join the independent case source");
  check(!equal(rule["source"]["sha256"], source["archive"]["sha256"]),
        "Program source cannot supply its own independent reference");
  const auto &archive = archive_members(source, discovery);
  for (const auto &location : match["closure"].items()) check_location(archive, location, false);
  for (const auto &location : match["semantic_evidence"].items()) check_location(archive, location, true);
  const auto domain = match["input_domain"];
  const auto kind = domain["kind"].text();
  if (!domain.null()) {
    check(equal(domain, candidate["input_domain"]) && (kind == "octets" || kind == "ascii" || kind == "finite") &&
              domain["maximum_bytes"].is_integer() && domain["maximum_bytes"].integer() > 0 &&
              domain["maximum_bytes"].integer() <= 4096, "Unsupported or crossed source input domain");
    check_location(archive, domain["source"], true);
    if (kind == "finite") {
      const auto proof = document(domain["complete_domain_proof"]);
      check(proof["schema"].text() == "unllm.program-input-domain/1" &&
                equal(proof["source"], domain["source"]) && equal(proof["values"], domain["values"]),
            "Finite program domain lacks complete source proof");
    }
  }
  auto cases = Json::array();
  std::set<std::string> inputs, outputs;
  bool non_identity = false;
  for (const auto &row : rule["cases"].items()) {
    check(row["line"].integer() > 0 && row["input_hex"].is_string() && row["output_hex"].is_string(),
          "Witness lacks a pinned source position or bytes");
    const auto in = decode_hex(row["input_hex"].text()), out = decode_hex(row["output_hex"].text());
    check(in.size() <= 4096 && out.size() <= 4096 && inputs.insert(in).second, "Duplicate or oversized independent witness");
    check(domain.null() || domain_accepts(domain, row["input_hex"].text(), in), "Independent witness is outside the source domain");
    outputs.insert(out);
    non_identity = non_identity || in != out;
    cases.push(object({{"input_hex", row["input_hex"]}, {"expected", row["output_hex"]}, {"witnesses", n(1)}}));
  }
  check(inputs.size() >= 2 && inputs.size() <= 32 && outputs.size() >= 2 && non_identity,
        "Program witnesses do not distinguish identity and constant output");
  if (!domain.null()) {
    std::size_t refusals = 0;
    for (const auto &test : candidate["cases"].items()) {
      if (!test["refuse"].flag()) continue;
      const auto hex = test["bytes_hex"].text();
      check(!domain_accepts(domain, hex, decode_hex(hex)), "Refusal witness is inside the reviewed domain");
      cases.push(object({{"input_hex", s(hex)}, {"refuse", b(true)}, {"witnesses", n(0)}}));
      ++refusals;
    }
    check(refusals == 1, "Expected one out-of-domain preservation control");
  }
  return {cases, object({{"discovery", source["discovery"]}, {"oracle", rule["source"]},
                         {"input_domain", domain}, {"operation", s(group)}}), group, "source_module"};
}
} // namespace v5::bulk_acceptance
