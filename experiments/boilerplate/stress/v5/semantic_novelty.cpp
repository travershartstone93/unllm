#include "semantic_novelty.h"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <iostream>
#include <tuple>

namespace v5::novelty {
namespace {
Json normalize(const Json &value, bool exact_numeric_kind = false) {
  // Preserve scalar kind, numeric width, negative zero and object structure.
  // A typed integer that can be represented exactly in binary64 compares to
  // the same value observed as a real.
  if (value.is_number()) {
    if (value.is_integer() && (exact_numeric_kind ||
        value.integer() < -9007199254740992LL || value.integer() > 9007199254740992LL))
      return object({{"integer_exact", s(std::to_string(value.integer()))}});
    const auto number = value.real();
    check(std::isfinite(number), "Nonfinite audit probe");
    char bits[17]{};
    auto result = std::to_chars(bits, bits + sizeof bits, std::bit_cast<uint64_t>(number), 16);
    check(result.ec == std::errc{}, "Cannot encode numeric audit probe");
    return object({{"binary64", s(std::string(bits, result.ptr))}});
  }
  if (value.is_array()) {
    auto values = Json::array();
    for (const auto &item : value.items()) values.push(normalize(item, exact_numeric_kind));
    return object({{"array", values}});
  }
  if (value.is_object()) {
    auto values = Json::object();
    for (const auto &[name, item] : value.members()) values.set(name, normalize(item, exact_numeric_kind));
    return object({{"object", values}});
  }
  return value;
}

std::string shape(const Json &value) {
  if (value.is_number()) return "number";
  if (value.is_string()) return "text";
  if (value.is_boolean()) return "logical";
  if (value.is_array()) {
    std::set<std::string> elements;
    for (const auto &item : value.items()) elements.insert(shape(item));
    std::string result = "array";
    for (const auto &element : elements) result += "/" + element;
    return result;
  }
  return value.is_object() ? "object" : "null";
}

std::string input_key(const Probe &probe) {
  return digest(object({{"protocol", s(probe.protocol)},
                       {"arguments", normalize(probe.arguments, probe.protocol == "standard-lisp-values/1")}}));
}

std::string output_key(const Probe &probe) {
  return digest(object({{"outcome", s(probe.outcome)},
                       {"value", normalize(probe.value, probe.protocol == "standard-lisp-values/1")}}));
}

std::string probe_shape(const Probe &probe) {
  std::string result = probe.protocol;
  for (const auto &arg : probe.arguments.items()) result += ":" + shape(arg);
  return result;
}

Json probe_json(const Probe &probe) {
  return object({{"arguments", probe.arguments}, {"input_sha256", s(input_key(probe))},
                 {"protocol", s(probe.protocol)}, {"outcome", s(probe.outcome)}, {"value", probe.value},
                 {"output_sha256", s(output_key(probe))}, {"declared_radius", Json::real(probe.radius)},
                 {"evidence", probe.evidence}});
}

enum class Comparison { exact, weak, different };
Comparison compare(const Probe &a, const Probe &b) {
  if (a.outcome != b.outcome) return Comparison::different;
  if (output_key(a) == output_key(b)) return Comparison::exact;
  if (a.value.is_number() && b.value.is_number() && (a.radius > 0 || b.radius > 0) &&
      std::abs(static_cast<long double>(a.value.real()) - b.value.real()) <= a.radius + b.radius)
    return Comparison::weak;
  return Comparison::different;
}

struct Indexed {
  const Record &row;
  std::map<std::string, const Probe *> inputs;
  std::set<std::string> shapes;
  std::size_t conflicting_inputs = 0;

  explicit Indexed(const Record &source) : row(source) {
    std::set<std::string> conflict;
    for (const auto &probe : row.probes) {
      shapes.insert(probe_shape(probe));
      const auto key = input_key(probe);
      const auto [it, first] = inputs.emplace(key, &probe);
      if (!first && compare(*it->second, probe) != Comparison::exact) conflict.insert(key);
    }
    conflicting_inputs = conflict.size();
    for (const auto &key : conflict) inputs.erase(key);
  }

  Json summary() const {
    auto shapes_json = Json::array(), fingerprints = Json::array(), names = Json::array();
    for (const auto &item : shapes) shapes_json.push(s(item));
    for (const auto &alias : row.aliases) names.push(s(alias));
    for (const auto &[input, probe] : inputs)
      fingerprints.push(object({{"input", s(input)}, {"output", s(output_key(*probe))}}));
    return object({{"record_id", s(row.id)}, {"origin", s(row.origin)}, {"operation", s(row.operation)},
                   {"canonical_anchor", s(row.anchor)}, {"aliases", names}, {"profile", s(row.profile)},
                   {"declared_domain", row.domain}, {"typed_shapes", shapes_json}, {"provenance", row.provenance},
                   {"evidence_state", s(row.evidence_state)}, {"unique_inputs", n(inputs.size())},
                   {"conflicting_inputs", n(conflicting_inputs)}, {"fingerprint_sha256", s(digest(fingerprints))},
                   {"inherited_fingerprint_sha256", s(row.fingerprint)}});
  }
};

struct Neighbors {
  std::set<std::string> aliases;
  bool anchor = false, inherited_fingerprint = false;
  std::size_t shared = 0, exact = 0, weak = 0, different = 0;
  std::set<std::string> shared_shapes, varying_outputs;
  const Probe *left = nullptr, *right = nullptr;
};

Neighbors pair(const Indexed &a, const Indexed &z) {
  Neighbors result;
  std::ranges::set_intersection(a.row.aliases, z.row.aliases, std::inserter(result.aliases, result.aliases.end()));
  result.anchor = !a.row.anchor.empty() && a.row.anchor == z.row.anchor;
  result.inherited_fingerprint = !a.row.fingerprint.empty() && a.row.fingerprint == z.row.fingerprint;
  std::ranges::set_intersection(a.shapes, z.shapes, std::inserter(result.shared_shapes, result.shared_shapes.end()));
  if (result.shared_shapes.empty()) return result;
  for (const auto &[key, x] : a.inputs) {
    const auto it = z.inputs.find(key);
    if (it == z.inputs.end()) continue;
    ++result.shared;
    const auto *y = it->second;
    switch (compare(*x, *y)) {
    case Comparison::exact:
      ++result.exact;
      if (x->outcome == "value") result.varying_outputs.insert(output_key(*x));
      break;
    case Comparison::weak:
      ++result.weak;
      break;
    case Comparison::different:
      ++result.different;
      if (!result.left) { result.left = x; result.right = y; }
      break;
    }
  }
  return result;
}

Json peer_result(const Indexed &a, const Indexed &z, const Neighbors &found, const std::string &state) {
  auto aliases = Json::array(), shared = Json::array(), next = Json::array();
  for (const auto &item : found.aliases) aliases.push(s(item));
  for (const auto &item : found.shared_shapes) shared.push(s(item));
  if (found.different == 0) {
    const auto add = [&](const Indexed &source, const Indexed &target) {
      for (const auto &[key, probe] : source.inputs) {
        if (next.size() >= 2) break;
        if (target.inputs.contains(key) || !found.shared_shapes.contains(probe_shape(*probe))) continue;
        next.push(object({{"from", s(source.row.id)}, {"compare_with", s(target.row.id)},
                          {"previously_observed_on_target", b(false)}, {"input", probe_json(*probe)}}));
        break;
      }
    };
    add(a, z);
    add(z, a);
  }
  Json counterexample;
  if (found.left) counterexample = object({{"incoming", probe_json(*found.left)}, {"comparison", probe_json(*found.right)}});
  return object({{"record_id", s(z.row.id)}, {"origin", s(z.row.origin)}, {"operation", s(z.row.operation)},
    {"relationship", s(state)}, {"aliases", aliases}, {"same_canonical_anchor", b(found.anchor)},
    {"same_inherited_fingerprint", b(found.inherited_fingerprint)}, {"shared_typed_shapes", shared},
    {"common_inputs", n(found.shared)}, {"matching_exact", n(found.exact)}, {"matching_intervals", n(found.weak)},
    {"different_outputs", n(found.different)}, {"distinct_matching_values", n(found.varying_outputs.size())},
    {"counterexample", counterexample}, {"possible_followup_inputs", next}});
}
} // namespace

std::string normalized(std::string value) {
  std::string clean;
  for (const unsigned char byte : value) {
    if (byte >= 'a' && byte <= 'z') clean += char(byte);
    else if (byte >= 'A' && byte <= 'Z') clean += char(byte + ('a' - 'A'));
    else if (byte >= '0' && byte <= '9') clean += char(byte);
  }
  return clean;
}

void add_alias(Record &record, const Json &name) {
  const auto value = name.text();
  if (value.empty()) return;
  const auto id = normalized(value);
  if (!id.empty()) record.aliases.insert(id);
  if (const auto at = value.find_last_of(".:"); at != value.npos && at + 1 < value.size())
    record.aliases.insert(normalized(value.substr(at + 1)));
  for (const std::string prefix : {"native_", "gmp_", "mpfr_", "gnumeric_", "gsl_sf_", "gsl_", "openformula_", "f_"})
    if (value.starts_with(prefix) && value.size() > prefix.size())
      record.aliases.insert(normalized(value.substr(prefix.size())));
}

std::optional<double> hex64(const Json &value) {
  const auto text = value.text();
  if (text.size() != 16) return {};
  uint64_t bits{};
  const auto parse = std::from_chars(text.data(), text.data() + text.size(), bits, 16);
  if (parse.ec != std::errc{} || parse.ptr != text.data() + text.size()) return {};
  const auto decoded = std::bit_cast<double>(bits);
  if (!std::isfinite(decoded)) return {};
  return decoded;
}

Json compare_records(const std::vector<Record> &records, std::size_t minimum_matches) {
  check(records.size() <= 6000 && minimum_matches >= 2, "Unsupported semantic audit bound");
  std::set<std::string> ids;
  std::vector<Indexed> views;
  views.reserve(records.size());
  auto inventory = Json::array(), incoming = Json::array();
  std::map<std::string, std::size_t> totals, dispositions;
  for (const auto &row : records) {
    check(ids.insert(row.id).second, "Duplicate semantic audit record: " + row.id);
    ++totals[row.origin];
    views.emplace_back(row);
    inventory.push(views.back().summary());
  }
  for (const auto &a : views) {
    if (!a.row.origin.starts_with("incoming_")) continue;
    auto peers = Json::array();
    std::size_t compatible = 0, common = 0, discriminated = 0, held = 0;
    for (const auto &z : views) {
      if (a.row.id == z.row.id) continue;
      const auto found = pair(a, z);
      compatible += !found.shared_shapes.empty();
      common += found.shared > 0;
      const bool semantic_hint = found.anchor || found.inherited_fingerprint || !found.aliases.empty();
      const bool finite_match = found.varying_outputs.size() >= minimum_matches && found.exact >= minimum_matches;
      const bool retained_enrolled_difference = a.row.origin.starts_with("incoming_enrolled_") &&
          z.row.origin.starts_with("incoming_enrolled_") && found.different;
      if (!semantic_hint && !finite_match && !retained_enrolled_difference) continue;
      std::string relationship;
      if (found.anchor || found.inherited_fingerprint) {
        relationship = found.different ? "canonical_conflict" : "canonical_overlap";
        ++held;
      } else if (found.different) {
        relationship = "counterexample_at_typed_input";
        ++discriminated;
      } else {
        relationship = finite_match ? "ambiguous_common_behavior" : "semantic_overlap_unresolved";
        ++held;
      }
      peers.push(peer_result(a, z, found, relationship));
    }
    const std::string status = a.inputs.empty() || a.conflicting_inputs ? "insufficient_independent_inputs"
        : held > 0 ? "held_overlap_review"
        : discriminated > 0 ? "discriminated_for_reported_peers"
        : "no_supported_overlap_evidenced";
    ++dispositions[status];
    auto result = a.summary();
    result.set("disposition", s(status));
    result.set("candidate_execution_count", n(0));
    result.set("qualification_credit", n(0));
    result.set("typed_comparison_peers", n(compatible));
    result.set("common_input_peers", n(common));
    result.set("counterexample_peers", n(discriminated));
    result.set("held_peers", n(held));
    result.set("peers", peers);
    incoming.push(result);
  }
  auto counts = Json::object(), disposition_counts = Json::object();
  for (const auto &[origin, count] : totals) counts.set(origin, n(count));
  for (const auto &[name, count] : dispositions) disposition_counts.set(name, n(count));
  return object({{"schema", s("unllm.semantic-novelty-audit/1")}, {"origin_counts", counts},
    {"incoming_dispositions", disposition_counts}, {"incoming_denominator", n(incoming.size())},
    {"source_inventory", inventory}, {"incoming", incoming}, {"target_executions", n(0)},
    {"qualification_credit", n(0)}, {"production_activation", b(false)}});
}

Json audit(const Json &policy) {
  check(policy["schema"].text() == "unllm.semantic-novelty-policy/1" &&
        policy["rule"].text() == "typed-common-probes/1" && policy["minimum_nonconstant_matches"].integer() == 2,
        "Unsupported semantic novelty policy");
  auto sources = Json::array();
  const auto records = load_records(policy, sources);
  auto result = compare_records(records, 2);
  result.set("inputs", sources);
  result.set("rule", policy["rule"]);
  result.set("plan", policy["plan"]);
  result.set("baseline", policy["baseline"]);
  result.set("catalog_comparators", policy["catalog_comparators"]);
  result.set("reserved", policy["reserved"]);
  if (policy["standard_sources"].is_array() || policy["additional_comparators"].is_array()) {
    result.set("standard_sources", policy["standard_sources"]);
    result.set("standard_development", b(policy["standard_development"].flag()));
    result.set("additional_comparators", policy["additional_comparators"]);
    std::map<std::string, std::set<std::string>> by_anchor;
    for (const auto &row : records)
      if (!row.anchor.empty()) by_anchor[row.anchor].insert(row.id);
    auto anchored = Json::array();
    for (const auto &[anchor, members] : by_anchor) {
      if (members.size() < 2) continue;
      auto ids = Json::array();
      for (const auto &id : members) ids.push(s(id));
      anchored.push(object({{"canonical_anchor", s(anchor)}, {"records", ids}, {"promotion", s("review_required")}}));
    }
    auto edges = Json::array();
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto &incoming : result["incoming"].items()) {
      const auto id = incoming["record_id"].text();
      for (const auto &peer : incoming["peers"].items()) {
        const auto other = peer["record_id"].text(), relationship = peer["relationship"].text();
        if (relationship != "ambiguous_common_behavior" && relationship != "canonical_overlap" &&
            relationship != "canonical_conflict" && relationship != "semantic_overlap_unresolved") continue;
        if (!seen.emplace(std::min(id, other), std::max(id, other)).second) continue;
        edges.push(object({{"incoming", s(id)}, {"peer", peer}, {"promotion", s("review_required")}}));
      }
    }
    result.set("alias_review", object({{"canonical_groups", anchored}, {"comparison_edges", edges},
        {"rule", s("Finite overlaps nominate review and do not establish transitive equivalence.")}}));
  }
  return result;
}
} // namespace v5::novelty

int main(int argc, char **argv) try {
  using namespace v5;
  using namespace v5::novelty;
  check(argc == 4, "Usage: v5-semantic-novelty POLICY_JSON SHA256 NEW_REPORT_JSON");
  check(!fs::exists(argv[3]), "Use a new audit report path");
  const auto policy = pinned_json(argv[1], argv[2]);
  auto result = audit(policy);
  result.set("policy_sha256", s(argv[2]));
  bulk_acceptance::store_json(argv[3], result);
  std::cout << canonical(result["incoming_dispositions"]) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
