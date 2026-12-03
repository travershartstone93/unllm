#include "qualified_binding_view.h"

#include <algorithm>
#include <iostream>
#include <numeric>
#include <tuple>

using namespace v5;
using binding_admission::object;
namespace {
struct Row {
  std::string identity, family, logical_id, workflow;
  std::vector<std::string> aliases;
  Json proof;
  bool predecessor = false;
};

bool same_json(const Json &a, const Json &b) { return canonical(a) == canonical(b); }
bool same_pin(const Json &a, const Json &b) {
  return required_text(a, "sha256") == required_text(b, "sha256");
}

binding_admission::Package read_catalog(const Json &ref) {
  const auto root = fs::canonical(required_text(ref, "path"));
  auto manifest = pinned_json(root / "manifest.json", required_text(ref, "sha256"));
  const auto status = manifest["status"].text();
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1" &&
            (status == "local staged review" || status == "local additive staged review"),
        "Expected an isolated reviewed catalog");
  return {root, manifest};
}

Json observed(const Json &contract, const char *field) {
  const auto claim = contract["claims"][field];
  return claim["status"].text() == "observed" ? claim["detail"] : Json{};
}

Row make_row(const Json &contract, const Json &exact, bool predecessor) {
  const auto face = contract["interface"], record = exact["record"], raw = exact["raw"];
  const auto from = required_text(face, "structural_input"), to = required_text(face, "structural_output");
  const auto parameters = face["parameters"];
  auto identity = object({{"from", Json::string(from)}, {"to", Json::string(to)},
      {"input", face["semantic_input"]}, {"output", face["semantic_output"]}, {"parameters", parameters},
      {"preconditions", observed(contract, "preconditions")}, {"postconditions", observed(contract, "postconditions")}});
  Row row;
  row.predecessor = predecessor;
  row.identity = digest(identity);
  row.logical_id = record["logical_id"].text();
  row.family = contract["primary_family"].text();
  if (row.family.empty()) row.family = "unclassified";
  row.aliases.push_back("identity:" + row.identity);
  auto add_alias = [&](const Json &value) {
    if (value.is_string() && !value.text().empty())
      row.aliases.push_back("effect:" + digest(object({{"effect", value},
          {"from", Json::string(from)}, {"to", Json::string(to)}, {"parameters", parameters}})));
  };
  add_alias(contract["capability_id"]);
  add_alias(raw["effect"]);
  const auto implementation = contract["source"]["implementation_sha256"];
  if (face["callable"].is_string() && implementation.is_string() && !implementation.text().empty())
    row.aliases.push_back("callable:" + digest(object({{"call", face["callable"]}, {"header", implementation},
          {"from", Json::string(from)}, {"to", Json::string(to)}})));
  row.proof = object({{"identity", identity}, {"identity_sha256", Json::string(row.identity)},
                       {"family", Json::string(row.family)}, {"qualified", exact}});
  return row;
}

void add_catalog(std::vector<Row> &rows, Json &exclusions, const Json &ref, bool predecessor) {
  const auto pkg = read_catalog(ref);
  const auto bindings = pkg.json("qualified-bindings.json");
  check(bindings["schema"].text() == "unllm.qualified-row-bindings/1" && bindings["records"].is_array(),
        "Missing ordinary exact-binding roster");
  PinnedDatabase db(pkg.root / "contracts.sqlite", pkg.pin("contracts.sqlite"));
  const binding_admission::QualifiedBindingView exact_view(pkg);
  const auto raw = pkg.json("bundle/providers/contracts.json")["providers"];
  if (predecessor) {
    // The existing compatibility projection can conservatively identify prior
    // coverage even when a retained binding was not promoted to the exact view.
    for (const auto &contract : pkg.json("contracts.json").items())
      if (contract["qualification"]["level"].text() == "ordinary-emission-tested" &&
          contract["interface"]["structural_input"].is_string() && contract["interface"]["structural_output"].is_string())
        rows.push_back(make_row(contract, {}, true));
  }
  for (const auto &entry : bindings["records"].items()) {
    const auto record = entry["binding"], key = record["key"];
    const auto id = required_text(key, "binding_id");
    const auto from = required_text(key, "from"), to = required_text(key, "to");
    const auto contract = pkg.json(required_text(entry, "contract"));
    std::string reason;
    if (record["qualification"].text() != "ordinary-emission-tested") reason = "not_ordinary";
    else if (record["effect"].text().empty()) reason = "connector";
    else if (observed(contract, "postconditions").null()) reason = "postcondition_unobserved";
    if (!reason.empty()) {
      if (!predecessor) exclusions.push(object({{"binding", Json::string(id)}, {"reason", Json::string(reason)}}));
      continue;
    }
    const auto proof = exact_view.select(db.get(), raw, id, from, to, {"postconditions"});
    check(!proof.null() && same_json(proof["record"], record), "Exact roster differs from qualification for " + id);
    auto row = make_row(contract, proof, predecessor);
    if (!predecessor && pkg.manifest["interfaces"]["frame_metadata"].is_object() &&
        from == "in:application/zstd" && to == "out:application/json") {
      const auto file = fs::path(required_text(entry, "contract")).parent_path().string() + "/scope.json";
      if (pkg.manifest["files"].contains(file)) {
        const auto scope = pkg.json(file);
        const auto field = scope["field"].text();
        if ((field == "declared_size" && scope["unit"].text() == "declared_uncompressed_bytes") ||
            (field == "compressed_extent" && scope["unit"].text() == "compressed_first_frame_bytes"))
          row.workflow = "zstd-spool";
      }
    }
    rows.push_back(std::move(row));
  }
}

Json sample(const Json &policy, const Json &predecessor, const Json &prior, const Json &target) {
  auto exclusions = Json::array();
  std::vector<Row> rows;
  add_catalog(rows, exclusions, predecessor, true);
  for (const auto &ref : prior.items()) add_catalog(rows, exclusions, ref, true);
  const auto first_target = rows.size();
  add_catalog(rows, exclusions, target, false);
  // Join transitively so a known alias cannot create a fresh group merely by
  // matching a previously excluded row through a different proof.
  std::vector<std::size_t> group(rows.size());
  std::iota(group.begin(), group.end(), 0);
  auto root = [&](std::size_t n) {
    while (group[n] != n) {
      group[n] = group[group[n]];
      n = group[n];
    }
    return n;
  };
  std::map<std::string, std::size_t> marks;
  for (std::size_t i = 0; i < rows.size(); ++i)
    for (const auto &alias : rows[i].aliases) {
      const auto [it, inserted] = marks.emplace(alias, i);
      if (!inserted) group[root(i)] = root(it->second);
    }
  std::set<std::size_t> inherited;
  for (std::size_t i = 0; i < first_target; ++i) inherited.insert(root(i));
  std::map<std::size_t, std::vector<const Row *>> distinct;
  auto overlaps = Json::array();
  for (std::size_t i = first_target; i < rows.size(); ++i) {
    const auto id = root(i);
    if (inherited.contains(id)) overlaps.push(Json::string(rows[i].logical_id));
    else distinct[id].push_back(&rows[i]);
  }
  const auto seed = required_text(policy["sample"], "seed");
  auto rank = [&](const std::string &id) { return sha256(seed + "\n" + id); };
  using Ranked = std::pair<std::string, Json>;
  std::map<std::string, std::vector<Ranked>> strata;
  auto aliases = Json::array();
  for (auto &[_, group_rows] : distinct) {
    std::ranges::sort(group_rows, [](const Row *a, const Row *b) {
      return std::tie(a->identity, a->logical_id) < std::tie(b->identity, b->logical_id);
    });
    const auto &row = *group_rows.front();
    auto matched = Json::array();
    for (const auto *entry : group_rows) matched.push(Json::string(entry->logical_id));
    if (matched.size() > 1) aliases.push(matched);
    auto draw = row.proof.clone();
    draw.set("workflow", row.workflow.empty() ? Json{} : Json::string(row.workflow));
    draw.set("alias_bindings", matched);
    draw.set("logical_id", Json::string(row.logical_id));
    strata[row.family].emplace_back(rank(row.identity), draw);
  }
  std::vector<std::string> families;
  for (auto &[family, items] : strata) {
    families.push_back(family);
    std::ranges::sort(items, {}, &Ranked::first);
  }
  std::ranges::sort(families, {}, rank);
  const auto budget = policy["sample"]["target"].integer();
  check(budget > 0 && budget <= 2500, "Invalid independent draw bound");
  const auto count = std::min(distinct.size(), static_cast<std::size_t>(budget));
  auto drawn = Json::array();
  for (std::size_t round = 0; drawn.size() < count; ++round)
    for (const auto &family : families) {
      const auto &items = strata.at(family);
      if (round < items.size() && drawn.size() < count) {
        auto item = items[round].second;
        item.set("rank_sha256", Json::string(items[round].first));
        drawn.push(item);
      }
    }
  return object({{"schema", Json::string("unllm.v5-bulk-consumer-draw/1")}, {"predecessor", predecessor},
       {"prior_stages", prior}, {"target", target}, {"sample_denominator", Json::number(count)},
       {"contract_distinct_candidates", Json::number(distinct.size())},
       {"eligible_target_exact_rows", Json::number(rows.size() - first_target)}, {"sample", drawn},
       {"inherited_or_prior_overlap", overlaps}, {"consolidated_aliases", aliases}, {"excluded", exclusions}});
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 6, "Usage: v5-bulk-consumer-sample POLICY SHA pilot|bulk RETURN SHA");
  const auto policy = pinned_json(argv[1], argv[2]), receipt = pinned_json(argv[4], argv[5]);
  const std::string mode = argv[3];
  check(policy["schema"].text() == "unllm.v5-bulk-consumer-policy/1" && (mode == "pilot" || mode == "bulk"),
        "Unsupported consumer policy or mode");
  const auto selection = policy[mode];
  const auto approved = policy["approval"], batch = policy["batch"];
  const auto authorization = pinned_json(required_text(approved, "path"), required_text(approved, "sha256"));
  check(authorization["decision"].text() == "approved" && same_pin(authorization["proposal"], batch) &&
            canonical(receipt["production_activation"]) == "false", "Scope of the batch is not authorized");
  check(receipt["status"].text() == "verified", "Require the verified producer return");
  const auto target = receipt.contains("catalog") ? receipt["catalog"] : receipt["package"];
  const auto prior = selection["previous_stages"], predecessor = selection["predecessor"];
  if (mode == "pilot") {
    check(selection["proof"]["sha256"].text() == argv[5] && same_json(receipt["parent"], predecessor) &&
              same_json(target, selection["target"]), "Pilot return or catalog differs from the freeze");
  } else {
    const auto checked = receipt.contains("decision") ? receipt["decision"] : receipt["authorization"];
    const auto grant_pin = required_text(checked, "sha256");
    const auto grant = pinned_json(required_text(checked, "path"), grant_pin);
    const auto proposal = grant.contains("proposal") ? grant["proposal"] : grant["batch"];
    check(grant["decision"].text() == "approved" && same_pin(proposal, batch),
          "Bulk return does not bind the approved batch");
    const auto parent = receipt["parent"];
    bool accepted = same_pin(parent, predecessor);
    for (const auto &ref : prior.items()) accepted |= same_pin(parent, ref);
    check(accepted, "Bulk predecessor is outside the pinned comparison union");
  }
  auto output = sample(policy, predecessor, prior, target);
  output.set("policy_sha256", Json::string(argv[2]));
  output.set("producer_return_sha256", Json::string(argv[5]));
  std::cout << canonical(output) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
