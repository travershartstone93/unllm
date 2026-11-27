#include "package_record.h"
#include "transfer_support.h"
#include <iostream>
#include <map>

namespace {
using namespace v5;

bool lookup_binding(const fs::path &exe, const fs::path &package, const std::string &pin,
                    const Json &row, bool qualified) {
  Args args{exe, package, pin, required_text(row, "from"), required_text(row, "to")};
  if (qualified) args.push_back("--qualified");
  const auto id = required_text(row, "id");
  args.insert(args.end(), {"--binding", id});
  const auto hits = Json::parse(run(args));
  check(hits.is_array() && hits.size() <= 1, "Ambiguous H1b lookup: " + id);
  if (!hits.size()) return false;
  check(canonical(hits.at(0)) == canonical(row), "H1b lookup changed active binding: " + id);
  return true;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 8, "Usage: v5-h1b-membership-check PACKAGE PIN REVIEW PIN ACTIVE_BUNDLE PIN NEW_DIR");
  const fs::path package = argv[1], active = argv[5], work = argv[7];
  const std::string catalog_pin = argv[2], review_pin = argv[4], active_pin = argv[6];
  const auto review = pinned_json(argv[3], review_pin);
  const auto manifest = pinned_json(package / "manifest.json", catalog_pin);
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["baseline_sha256"].text() == active_pin &&
            review["schema"].text() == "unllm.h1b-staged-review/1" &&
            review["package_sha256"].text() == catalog_pin &&
            review["active_manifest_sha256"].text() == active_pin &&
            review["activation_performed"].is_boolean() && !review["activation_performed"].flag(),
        "Unbound H1b review");
  verify_bundle_files(active, active_pin);
  const auto rows = Json::parse(read_file(active / "providers/contracts.json"))["providers"];
  const auto dispositions = review["active_dispositions"];
  check(rows.is_array() && dispositions.is_array() && rows.size() > 0 && rows.size() == dispositions.size(),
        "Review does not account for the full active binding inventory");
  std::map<std::string, Json> reviewed;
  for (const auto &entry : dispositions.items()) {
    const auto id = required_text(entry["binding"]["key"], "binding_id");
    check(reviewed.emplace(id, entry).second, "Duplicate H1b binding: " + id);
  }
  std::map<std::string, std::int64_t> counts{
      {"regular-stage-active", 0}, {"imported-active", 0}, {"qualified-opt-in", 0},
      {"detached-evidence-only", 0}, {"earlier-parent-evidence", 0}, {"pending-qualification", 0}};
  const auto exe = fs::canonical("/proc/self/exe").parent_path() / "v5-contract-lookup";
  const bool has_opt_in = manifest["interfaces"].contains("qualified_bindings");
  auto observations = Json::object();
  for (const auto &row : rows.items()) {
    const auto id = required_text(row, "id");
    const auto entry = reviewed.at(id), binding = entry["binding"];
    const auto key = binding["key"];
    check(!observations.contains(id) && key["component_id"].text() == row["brick"].text() &&
              key["from"].text() == row["from"].text() && key["to"].text() == row["to"].text() &&
              binding["binding_sha256"].text() == digest(row) && binding["logical_id"].text() == digest(key),
          "Review differs from the active binding: " + id);
    const auto verdict = required_text(entry, "verdict");
    check(counts.contains(verdict), "Unknown H1b disposition: " + verdict);
    ++counts.at(verdict);
    const bool compatibility = lookup_binding(exe, package, catalog_pin, row, false);
    const bool exact = has_opt_in && lookup_binding(exe, package, catalog_pin, row, true);
    check(compatibility == (verdict == "regular-stage-active" || verdict == "imported-active") &&
              exact == (verdict == "qualified-opt-in"),
          "H1b disposition differs from live lookup: " + id);
    if (!compatibility && !exact)
      (void)required_text(entry, "exclusion_reason");
    observations.set(id, Json::string(verdict));
  }
  auto totals = Json::object();
  for (const auto &[verdict, count] : counts) {
    const auto declared = review["active_counts"][verdict];
    check((declared.is_integer() && declared.integer() == count) ||
              (verdict == "qualified-opt-in" && count == 0 && declared.null() && !has_opt_in),
          "Incorrect H1b disposition total: " + verdict);
    totals.set(verdict, Json::number(count));
  }
  check(fs::create_directory(work), "Use a fresh H1b verification directory");
  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.h1b-membership-readback/1"));
  receipt.set("candidate_sha256", Json::string(catalog_pin));
  receipt.set("active_manifest_sha256", Json::string(active_pin));
  receipt.set("review_sha256", Json::string(review_pin));
  receipt.set("active_rows", Json::number(rows.size()));
  receipt.set("totals", totals);
  receipt.set("active_dispositions", observations);
  save(work / "receipt.json", canonical(receipt) + "\n");
  std::cout << "Full active H1b ledger agrees with both live lookup views\n";
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
