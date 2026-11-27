#include "transfer_support.h"
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace {
using namespace v5;

void equal(const Json &actual, const Json &expected, const std::string &field) {
  check(canonical(actual) == canonical(expected), "Review evidence differs at " + field);
}

std::string pinned_bytes(const fs::path &path, const std::string &pin) {
  check(fs::canonical(path) == path && fs::is_regular_file(fs::symlink_status(path)),
        "Missing or redirected review artifact: " + path.string());
  auto data = read_file(path, 4 * 1024 * 1024);
  check(sha256(data) == pin, "Review artifact digest mismatch: " + path.string());
  return data;
}

std::map<std::string, Args> git_leads(const std::string &bytes) {
  std::istringstream lines(bytes);
  std::map<std::string, Args> leads;
  for (std::string line; std::getline(lines, line);) {
    std::istringstream fields(line);
    Args row;
    for (std::string value; std::getline(fields, value, '\t');) row.push_back(value);
    check(row.size() == 5 && leads.emplace(row[0], row).second, "Malformed or repeated frozen Git lead");
  }
  return leads;
}

Json readback(const fs::path &root, const std::string &review_pin, const std::string &discovery_pin,
              const std::string &git_pin, const fs::path &registry_path, const std::string &registry_pin) {
  const auto manifest = Json::parse(pinned_bytes(root / "manifest.json", review_pin));
  fields_only(manifest, {"schema", "admission", "catalog_sha256", "inventory_sha256", "registry_sha256",
                         "discovery_sha256", "git_leads_sha256", "archive_sources", "bindings", "files",
                         "counts", "independent_qualifications", "execution_performed", "catalog_stage_performed"});
  check(manifest["schema"].text() == "unllm.h1b-pending-source-review/1" &&
            manifest["admission"].text() == "review-only" &&
            canonical(manifest["independent_qualifications"]) == "0" &&
            canonical(manifest["execution_performed"]) == "false" &&
            canonical(manifest["catalog_stage_performed"]) == "false", "Expected a review-only package");
  const auto files = manifest["files"];
  check(files.is_object() && files.size() <= 512, "Invalid review file inventory");
  std::set<std::string> verified;
  auto read = [&](const std::string &name, const std::string &pin) {
    const fs::path relative(name);
    check(!relative.empty() && relative.is_relative() && relative == relative.lexically_normal() &&
              relative.begin()->string() != ".." && required_text(files, name) == pin,
          "Invalid review member or mismatched pin: " + name);
    auto bytes = pinned_bytes(root / relative, pin);
    verified.insert(name);
    return bytes;
  };
  auto material = [&](const Json &reference, const std::string &pin) {
    fields_only(reference, {"path", "sha256", "bytes"});
    const auto name = "material/" + pin;
    check(reference["sha256"].text() == pin && reference["path"].text() == name,
          "Invalid material reference: " + name);
    const auto data = read(name, pin);
    equal(reference["bytes"], Json::number(data.size()), name);
  };

  check(manifest["discovery_sha256"].text() == discovery_pin && manifest["git_leads_sha256"].text() == git_pin &&
            manifest["registry_sha256"].text() == registry_pin &&
            manifest["archive_sources"].text() == "archive-sources.json", "Review differs from frozen inputs");
  const auto discovery = Json::parse(read("discovery.json", discovery_pin));
  check(discovery["schema"].text() == "unllm.h1b-source-discovery/1" &&
            discovery["results"].is_array() && manifest["bindings"].is_array(),
        "Invalid review or discovery cohort");
  equal(manifest["catalog_sha256"], discovery["package_sha256"], "catalog");
  equal(manifest["inventory_sha256"], discovery["inventory_sha256"], "inventory");
  equal(manifest["registry_sha256"], discovery["registry_sha256"], "registry");
  auto leads = git_leads(read("git-leads.tsv", git_pin));
  const auto source_records = Json::parse(read("archive-sources.json", required_text(files, "archive-sources.json")));
  const auto registry = Json::parse(pinned_bytes(registry_path, registry_pin));
  check(source_records.is_object() && registry["schema"].text() == "unllm.source-registry/1",
        "Invalid source records or registry");
  std::map<std::string, Json> approved;
  for (const auto &source : registry["sources"].items()) {
    const auto id = required_text(source, "id");
    if (!source_records.contains(id)) continue;
    const auto enclosed = source_records[id];
    fields_only(enclosed, {"source_record", "members", "project_license", "documentation", "examples"});
    equal(enclosed["source_record"], source, id + " source record");
    for (const auto &[name, pins] : source["members"].members())
      material(enclosed["members"][name], pins.at(1).text());
    equal(Json::number(enclosed["members"].size()), Json::number(source["members"].size()), id + " archive members");
    material(enclosed["project_license"], required_text(source["rights"], "notice_sha256"));
    for (const auto *field : {"documentation", "examples"})
      if (source.contains(std::string(field) + "_sha256"))
        material(enclosed[field], required_text(source, std::string(field) + "_sha256"));
    check(approved.emplace(id, enclosed).second, "Repeated frozen source record: " + id);
  }
  check(approved.size() == source_records.size(), "Review contains an unrecognized source record");

  std::map<std::string, Json> audited;
  for (const auto &entry : discovery["results"].items())
    check(audited.emplace(required_text(entry["binding"], "logical_id"), entry).second,
          "Repeated audited binding");
  std::size_t archived = 0, git = 0, missing = 0, examples = 0, composed = 0;
  std::set<std::string> distinct_inputs, used_sources;
  auto shared_profile = Json::array();
  for (const auto &listed : manifest["bindings"].items()) {
    fields_only(listed, {"binding_id", "logical_id", "review", "review_sha256", "source_status",
                         "has_archived_fixture"});
    const auto logical = required_text(listed, "logical_id");
    const auto expected = audited.at(logical), binding = expected["binding"];
    audited.erase(logical);
    const auto path = "bindings/" + logical + ".json";
    const auto id = required_text(binding["key"], "binding_id");
    check(listed["binding_id"].text() == id && listed["review"].text() == path, "Misidentified review record");
    const auto review = Json::parse(read(path, required_text(listed, "review_sha256")));
    fields_only(review, {"schema", "binding", "raw_binding", "ledger_revision", "archive_sources",
                         "outstanding_requirements", "admission", "independent_qualification", "execution_performed",
                         "source_status", "git_source"});
    const auto raw = review["raw_binding"];
    equal(review["binding"], binding, id + " identity");
    equal(review["ledger_revision"], expected["ledger_revision"], id + " ledger");
    check(digest(raw) == binding["binding_sha256"].text() && digest(binding["key"]) == logical &&
              review["schema"].text() == "unllm.h1b-pending-binding-review/1" &&
              review["admission"].text() == "review-only" && review["independent_qualification"].text() == "pending" &&
              canonical(review["execution_performed"]) == "false", "Review attempts to change binding or qualification: " + id);

    auto options = Json::array();
    auto requirements = expected["outstanding_requirements"];
    std::string status = "source-material-missing";
    bool has_fixture = false;
    for (const auto &match : expected["local_sources"].items()) {
      const auto source_id = required_text(match, "source");
      const auto &source = approved.at(source_id);
      used_sources.insert(source_id);
      const auto header = source["members"][required_text(match, "member")];
      equal(header["sha256"], binding["header_sha256"], id + " header");
      auto option = Json::object();
      for (const auto *key : {"source", "member", "exact_declaration", "related_declarations", "related_profiles",
                              "callable_listed", "exact_direct_job_fixtures"})
        option.set(key, match[key]);
      option.set("header", header);
      if (auto fixture = match["archive_example"]; fixture.is_object()) {
        const auto pin = required_text(fixture, "input_sha256");
        distinct_inputs.insert(pin);
        has_fixture = true;
        if (fixture["input_companion_required"].flag()) ++composed;
        auto ref = Json::object();
        ref.set("path", Json::string("material/" + pin));
        ref.set("sha256", fixture["input_sha256"]);
        ref.set("bytes", fixture["input_bytes"]);
        material(ref, pin);
        fixture.set("bytes", ref);
        fixture.set("origin", Json::string("archived-upstream-example"));
        option.set("fixture", fixture);
        const auto assertion = fixture["assertion"];
        const auto to = raw["to"].text();
        if (match["exact_declaration"].flag() && fixture["kind"].text() == "expected_value" &&
            !fixture["input_companion_required"].flag() && raw["args"].is_array() && !raw["args"].size() &&
            !raw.contains("when") && assertion["params"].is_object() && !assertion["params"].size() &&
            raw["from"].text() == "in:" + assertion["input_type"].text() &&
            (to == "strings" || to == "integers") && assertion["output_type"].text() == "application/json") {
          auto candidate = Json::object();
          candidate.set("binding_id", Json::string(id));
          candidate.set("input_type", assertion["input_type"]);
          candidate.set("input_sha256", fixture["input_sha256"]);
          candidate.set("value_port", raw["to"]);
          shared_profile.push(candidate);
        }
      }
      options.push(option);
    }
    if (options.size()) {
      ++archived;
      status = "archived-source";
      check(!review.contains("git_source"), "Archived binding has a competing Git lead: " + id);
    } else if (const auto found = leads.find(id); found != leads.end()) {
      ++git;
      status = "git-header-lead";
      const auto &row = found->second;
      const auto lead = review["git_source"];
      fields_only(lead, {"kind", "repository", "member", "revision", "header", "repository_root_license",
                         "scope_status", "license_applicability"});
      check(lead["kind"].text() == "git_header_lead" && lead["repository"].text() == row[1] &&
                lead["revision"].text() == row[2] && lead["member"].text() == row[3] &&
                binding["header_sha256"].text() == row[4] && lead["scope_status"].text() == "review-required" &&
                lead["license_applicability"].text() == "pending", "Git provenance differs: " + id);
      material(lead["header"], row[4]);
      if (lead.contains("repository_root_license"))
        material(lead["repository_root_license"], required_text(lead["repository_root_license"], "sha256"));
      requirements = Json::parse(R"(["reviewed_source_closure","exact_callable_approval","approved_qualification_route","independent_qualification_evidence"])");
      leads.erase(found);
    } else {
      ++missing;
      check(!review.contains("git_source"), "Unrecognized Git source: " + id);
    }
    equal(review["outstanding_requirements"], requirements, id + " approval requirements");
    equal(review["archive_sources"], options, id + " archive and fixture evidence");
    equal(listed["has_archived_fixture"], Json::boolean(has_fixture), id + " example count");
    check(review["source_status"].text() == status && listed["source_status"].text() == status,
          "Wrong source disposition: " + id);
    examples += has_fixture;
  }
  check(audited.empty() && leads.empty() && used_sources.size() == approved.size() && verified.size() == files.size(),
        "Review omits rows or has unused members");
  for (const auto &entry : fs::recursive_directory_iterator(root)) {
    const auto relative = entry.path().lexically_relative(root).string();
    check((entry.is_directory() && !entry.is_symlink()) || relative == "manifest.json" || verified.contains(relative),
          "Unpinned review artifact: " + relative);
  }
  auto counts = Json::object();
  counts.set("bindings", Json::number(archived + git + missing));
  counts.set("archived_sources", Json::number(archived));
  counts.set("git_header_leads", Json::number(git));
  counts.set("missing_source_material", Json::number(missing));
  counts.set("bindings_with_archived_fixtures", Json::number(examples));
  equal(manifest["counts"], counts, "package totals");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.h1b-source-review-readback/1"));
  receipt.set("review_sha256", Json::string(review_pin));
  receipt.set("discovery_sha256", Json::string(discovery_pin));
  receipt.set("counts", counts);
  receipt.set("file_pins_verified", Json::number(verified.size()));
  receipt.set("distinct_fixture_inputs", Json::number(distinct_inputs.size()));
  receipt.set("composed_input_examples", Json::number(composed));
  receipt.set("parameter_free_file_to_sequence_leads", shared_profile);
  receipt.set("independent_qualifications", Json::number(0));
  return receipt;
}
} // namespace

int main(int argc, char **argv) {
  try {
    check(argc == 8, "Usage: v5-h1b-source-review-check REVIEW REVIEW_SHA256 DISCOVERY_SHA256 GIT_SHA256 REGISTRY REGISTRY_SHA256 OUT");
    const auto receipt = readback(argv[1], argv[2], argv[3], argv[4], argv[5], argv[6]);
    check(fs::create_directory(argv[7]), "Readback output directory already exists");
    save(fs::path(argv[7]) / "receipt.json", canonical(receipt) + "\n");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
