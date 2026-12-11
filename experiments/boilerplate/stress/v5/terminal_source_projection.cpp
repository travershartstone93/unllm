#include "transfer_support.h"

#include <QCryptographicHash>
#include <QFile>
#include <iostream>
#include <map>
#include <set>

namespace {
using namespace v5;

constexpr std::uintmax_t archive_limit = 128 * 1024 * 1024;
constexpr auto terminal_schema = "unllm.bulk-qualification-return/1";

Json s(const std::string &value) { return Json::string(value); }
Json n(std::size_t value) { return Json::number(value); }
Json object(std::initializer_list<std::pair<const char *, Json>> fields) {
  auto result = Json::object();
  for (const auto &[key, value] : fields) result.set(key, value);
  return result;
}
bool same(const Json &a, const Json &b) { return canonical(a) == canonical(b); }

bool pin(const std::string &value) {
  return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos;
}

fs::path absolute_path(const std::string &name) {
  const fs::path path(name);
  check(path.is_absolute() && path != "/" && path.lexically_normal() == path &&
            name.find_first_of("\r\n\t") == name.npos && name.find('\0') == name.npos,
        "Invalid absolute source projection path");
  return path;
}

bool canonical_file(const fs::path &path) {
  std::error_code error;
  return fs::is_regular_file(fs::symlink_status(path, error)) && fs::canonical(path, error) == path && !error;
}

std::string file_digest(const fs::path &path, std::uintmax_t limit) {
  check(canonical_file(path) && fs::file_size(path) <= limit, "Source projection file is unavailable or exceeds its byte bound");
  QFile file(QFile::decodeName(path.c_str()));
  QCryptographicHash digest(QCryptographicHash::Sha256);
  check(file.open(QIODevice::ReadOnly) && digest.addData(&file), "Could not read a projected source object");
  return digest.result().toHex().toStdString();
}

Json read_pinned(const Json &ref, std::size_t limit = 64 * 1024 * 1024) {
  const auto path = absolute_path(required_text(ref, "path"));
  const auto expected = required_text(ref, "sha256");
  check(pin(expected) && canonical_file(path), "Invalid source projection input reference");
  const auto bytes = read_file(path, limit);
  check(sha256(bytes) == expected, "Source projection input pin differs: " + path.string());
  return Json::parse(bytes);
}

Json reference(const std::string &path, const std::string &sha) {
  return object({{"path", s(fs::canonical(absolute_path(path)).string())}, {"sha256", s(sha)}});
}

Json authority(const Json &policy) {
  const auto proof = read_pinned(policy["source_view"]["authority"]);
  check(proof["schema"].text() == "unllm.evaluator-development-scope/1" &&
            proof["decision"].text() == "approved" && proof["kind"].text() == "offline-terminal-consumer-readback" &&
            proof["production_activation"].is_boolean() && !proof["production_activation"].flag(),
        "Source projection lacks an approved offline consumer authority");
  (void)read_pinned(proof["source_return"]);
  return proof;
}

Json unwrap(const Json &policy, const Json &ref) {
  const auto published = read_pinned(ref);
  if (published["schema"].text() == terminal_schema) return ref;
  check(published["production_activation"].is_boolean() && !published["production_activation"].flag(),
        "Expected an offline published terminal return");
  const auto schema = published["schema"].text();
  const bool worksheet = schema == "unllm.miner-cumulative-worksheet-qualification-return/1";
  const bool image = schema == "unllm.gif2png-development-stage-return/1";
  check(worksheet || image, "Unsupported producer return envelope");
  const auto approval = authority(policy);
  Json inner, parent, catalog;
  if (worksheet) {
    check(same(approval["producer"], ref), "Worksheet producer crosses the approved source projection authority");
    const auto peer = published["peer_handoff"];
    inner = object({{"path", peer["terminal"]}, {"sha256", peer["terminal_sha256"]}});
    check(!inner["path"].null(), "Worksheet producer has no committed additive terminal");
    const auto review = peer["reviewed_readback"];
    check(same(review["sha256"], inner["sha256"]), "Worksheet reviewed handoff crosses its terminal");
    (void)read_pinned(review);
    bool listed = false;
    for (const auto &evidence : published["evidence"].items()) listed |= same(evidence, inner);
    check(listed, "Worksheet terminal is absent from the producer evidence");
    parent = published["prior_catalog"];
    catalog = published["local_stage"];
  } else {
    inner = published["ordinary_terminal"];
    parent = published["comparison_parent"];
    catalog = published["catalog"];
  }
  const auto committed = read_pinned(inner);
  check(committed["schema"].text() == terminal_schema && !committed["production_activation"].flag() &&
            same(committed["parent"], parent) && same(committed["catalog"], catalog),
        "Producer envelope crosses its committed generation");
  if (worksheet) {
    const auto ledger = published["committed_queue"]["sqlite"];
    check(ledger["path"].text() == committed["summary"]["queue"].text() + "/queue.sqlite" &&
              same(ledger["sha256"], committed["summary"]["terminal"]["sqlite_sha256"]) &&
              same(published["staged"], committed["net_new_selectable"]),
          "Worksheet envelope crosses its committed attempt ledger");
    std::set<std::string> ids;
    for (const auto &member : published["staged_job_ids"].items())
      check(ids.insert(member.text()).second, "Repeated worksheet staged job");
    for (const auto &member : committed["summary"]["selected"].items())
      check(ids.erase(required_text(member, "job")) == 1, "Worksheet staged job differs from the terminal");
    check(ids.empty(), "Worksheet producer reports jobs absent from the terminal");
  }
  return inner;
}

struct Requirement {
  fs::path destination;
  std::string sha;
  Json consumers = Json::array();
};

bool source_archive_required(const Json &member, bool boxed_policy) {
  if (!member["boxed_evidence"].null()) return boxed_policy;
  const auto candidate = member["candidate"], profile = candidate["profile"];
  if (profile["id"].text() != "standard-program-file/1" || member["descriptor"].null()) return false;
  const auto sig = member["descriptor"]["signature"];
  const bool image = profile["wire"].text() == "single-frame-gif-to-png/1" &&
                     sig["from"].text() == "image/gif" && sig["to"].text() == "image/png";
  return image || (profile["from"].text() == "application/json" && candidate["source_claim"]["signed_oracles"].is_array());
}

std::map<fs::path, Requirement> needs(const Json &inventory, bool boxed_policy) {
  const auto members = inventory["members"];
  check(inventory["schema"].text() == "unllm.terminal-consumer-inventory/1" && members.is_array() &&
            members.size() <= 2500 && inventory["member_denominator"].integer(-1) == static_cast<long long>(members.size()),
        "Expected an authenticated terminal inventory");
  std::map<fs::path, Requirement> result;
  for (const auto &member : members.items()) {
    if (!source_archive_required(member, boxed_policy)) continue;
    const auto ref = member["candidate"]["source"]["archive"];
    const auto destination = absolute_path(required_text(ref, "path"));
    const auto sha = required_text(ref, "sha256");
    check(pin(sha), "A source archive requirement lacks an exact digest");
    auto [it, inserted] = result.try_emplace(destination, Requirement{destination, sha});
    check(inserted || it->second.sha == sha, "Terminal crosses two digests at one source archive path");
    it->second.consumers.push(object({{"job", member["job"]}, {"logical_id", member["binding"]["logical_id"]},
        {"operation", member["descriptor"]["operation"]}, {"profile", member["candidate"]["profile"]["id"]}}));
  }
  return result;
}

struct Object {
  std::uintmax_t bytes;
  fs::path source;
};

class View {
  fs::path destination_root;
  std::vector<fs::path> roots;
  std::set<fs::path> destinations;
  std::map<std::string, Object> objects;
public:
  const Json proof;

  explicit View(const Json &policy) : proof(authority(policy)) {
    const auto data = read_pinned(proof["projection"], 16 * 1024 * 1024);
    check(data["schema"].text() == "unllm.read-only-cache-view/1" &&
              same(data["cache"], proof["declared_destination_root"]) &&
              same(data["roots"], proof["source_roots"]) && data["copied_object_bytes"].integer(-1) == 0,
          "Source cache projection crosses its approved roots or destination");
    (void)read_pinned(data["policy"]);
    destination_root = absolute_path(required_text(data, "cache"));
    destinations.insert(destination_root / "objects");
    const auto extra = policy["source_view"]["relocated_cache_roots"];
    check(extra.null() || (extra.is_array() && extra.size() <= 16), "Invalid relocated batch cache roots");
    for (const auto &root : extra.items())
      check(destinations.insert(absolute_path(root.text()) / "objects").second, "Repeated destination cache root");
    check(data["roots"].is_array() && data["roots"].size() > 0 && data["roots"].size() <= 16,
          "Invalid source cache root count");
    for (const auto &value : data["roots"].items()) {
      const auto root = absolute_path(value.text());
      check(std::ranges::find(roots, root) == roots.end(), "Repeated source cache root");
      roots.push_back(root);
    }
    const auto records = data["objects"];
    check(records.is_array() && records.size() <= 10000, "Source projection object table exceeds its bound");
    for (const auto &row : records.items()) {
      const auto sha = required_text(row, "sha256");
      const auto source = absolute_path(required_text(row, "source"));
      const auto size = row["bytes"].integer(-1);
      check(pin(sha) && size > 0 && row["bytes"].is_integer() &&
                absolute_path(required_text(row, "destination")) == destination_root / "objects" / sha &&
                std::ranges::any_of(roots, [&](const auto &root) { return source == root / "objects" / sha; }) &&
                objects.emplace(sha, Object{static_cast<std::uintmax_t>(size), source}).second,
            "Crossed content-addressed source projection row");
    }
  }

  Json resolve(const Requirement &required) const {
    const auto &path = required.destination;
    const auto &sha = required.sha;
    const auto projected = objects.find(sha);
    auto result = object({{"destination", s(path.string())}, {"expected_sha256", s(sha)}, {"affected_scope", required.consumers}});
    auto failure = [&](const std::string &reason) {
      result.set("state", s("unresolved"));
      result.set("reason", s(reason));
      return result;
    };
    const auto status = fs::symlink_status(path);
    if (fs::exists(status) && !canonical_file(path)) return failure("destination_is_not_a_canonical_regular_file");
    if (fs::is_regular_file(status) && fs::file_size(path) > 0) {
      const auto bytes = fs::file_size(path);
      if (bytes > archive_limit) return failure("archive_exceeds_consumer_byte_bound");
      const auto observed = file_digest(path, archive_limit);
      result.set("observed_destination_sha256", s(observed));
      if (observed != sha || (projected != objects.end() && bytes != projected->second.bytes))
        return failure("destination_contains_crossed_bytes");
      result.set("state", s("verified_at_destination"));
      result.set("bytes", n(bytes));
      return result;
    }
    if (!destinations.contains(path.parent_path()) || path.filename() != sha)
      return failure("no_authorized_content_addressed_destination");
    if (projected == objects.end()) return failure("expected_object_is_absent_from_pinned_projection");
    if (projected->second.bytes > archive_limit) return failure("archive_exceeds_consumer_byte_bound");
    std::error_code error;
    if (fs::canonical(path.parent_path(), error) != path.parent_path() || error)
      return failure("authorized_destination_directory_is_unavailable");

    auto tried = Json::array();
    std::vector<fs::path> candidates{projected->second.source};
    for (const auto &root : roots) {
      const auto candidate = root / "objects" / sha;
      if (candidate != candidates.front()) candidates.push_back(candidate);
    }
    for (const auto &candidate : candidates) {
      auto attempt = object({{"path", s(candidate.string())}});
      if (!canonical_file(candidate)) attempt.set("status", s("unavailable"));
      else if (fs::file_size(candidate) != projected->second.bytes) attempt.set("status", s("size_differs"));
      else if (file_digest(candidate, archive_limit) != sha) attempt.set("status", s("sha256_differs"));
      else {
        attempt.set("status", s("verified"));
        tried.push(attempt);
        result.set("attempts", tried);
        result.set("source", s(candidate.string()));
        result.set("bytes", n(projected->second.bytes));
        result.set("state", s("mount_verified_object"));
        result.set("destination_exists", Json::boolean(fs::exists(status)));
        return result;
      }
      tried.push(attempt);
    }
    result.set("attempts", tried);
    return failure("no_permitted_backing_object_matches_expected_digest_and_size");
  }
};

int plan(const Json &policy, const Json &inventory, const fs::path &output) {
  const View view(policy);
  const auto required = needs(inventory, !policy["boxed_expectations"].null());
  auto rows = Json::array();
  std::size_t mounts = 0, verified = 0;
  std::set<std::string> objects;
  std::size_t logical_bytes = 0;
  for (const auto &[path, requirement] : required) {
    const auto row = view.resolve(requirement);
    if (row["state"].text() != "unresolved") {
      ++verified;
      if (objects.insert(requirement.sha).second) logical_bytes += row["bytes"].integer();
    }
    if (row["state"].text() == "mount_verified_object") ++mounts;
    rows.push(row);
  }
  const auto report = object({{"schema", s("unllm.terminal-source-view/1")}, {"projection", view.proof["projection"]},
      {"terminal_sha256", inventory["return_sha256"]}, {"stage", inventory["stage"]}, {"objects", rows},
      {"state", s(verified == required.size() ? "ready" : "unresolved_source_dependencies")},
      {"required_destinations", n(required.size())}, {"verified_destinations", n(verified)}, {"mounts", n(mounts)},
      {"distinct_verified_objects", n(objects.size())}, {"verified_object_bytes", n(logical_bytes)},
      {"copied_object_bytes", n(0)}, {"operator_per_file_mappings", n(0)}});
  save(output, canonical(report) + "\n");
  return verified == required.size() ? 0 : 2;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 7, "Usage: v5-terminal-source-projection unwrap|plan POLICY POLICY_SHA INPUT INPUT_SHA NEW_OUTPUT");
  const auto policy = read_pinned(reference(argv[2], argv[3]));
  check(policy["schema"].text() == "unllm.terminal-consumer-policy/1", "Unexpected terminal consumer policy");
  const auto input = reference(argv[4], argv[5]);
  const auto output = fs::absolute(argv[6]);
  check(!fs::exists(fs::symlink_status(output)), "Expected a fresh source projection result");
  const std::string_view mode(argv[1]);
  if (mode == "unwrap") {
    save(output, canonical(unwrap(policy, input)) + "\n");
    return 0;
  }
  check(mode == "plan", "Unsupported source projection mode");
  return plan(policy, read_pinned(input), output);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
