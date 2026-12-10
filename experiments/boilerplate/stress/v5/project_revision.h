#pragma once
#include "object_job.h"
#include "unllm/symbolic/program.h"
#include <limits>

namespace v5 {
inline constexpr char file_delivery_profile[] = "unllm.file-goal-delivery/1";
inline constexpr char quick_stream_profile[] = "unllm.quick-stream-delivery/1";
inline constexpr char stream_revision_edit_schema[] = "unllm.stream-revision-edit/1";

inline bool can_revise_stream_sum(const Json &specification) {
  return specification["schema"].integer() == 1 && specification["input"].text() == "numbers" &&
      specification["output"].text() == "sum" && specification["steps"].is_array() &&
      specification["steps"].size() == 0;
}

inline Json apply_stream_edit(const Json &specification, const Json &edit, const std::string &request) {
  fields_only(edit, {"schema", "confirmation", "revision_request_sha256", "output",
                    "output_decimal_places", "follow_up_sha256", "edit_sha256"});
  check(can_revise_stream_sum(specification), "Expected an untransformed numeric sum");
  check(edit["schema"].text() == stream_revision_edit_schema &&
            edit["confirmation"].text() == "confirmed" &&
            edit["revision_request_sha256"].text() == request,
        "Expected an explicitly confirmed edit for this revision request");
  auto changed = specification.clone();
  const auto current_places = specification["output_decimal_places"];
  if (edit["output"].text() == "sum_count" && !edit.contains("output_decimal_places")) {
    check(!specification.contains("output_decimal_places"),
          "Sum and count would change the current sum format");
    changed.set("output", Json::string("sum_count"));
  } else {
    const auto places = edit["output_decimal_places"];
    check(edit["output"].text() == "sum" && places.is_integer() && places.integer() >= 1 &&
              places.integer() <= unllm::native::Program::max_sum_decimal_places,
          "Unsupported stream output change");
    check(places.integer() != current_places.integer(), "Choose a different decimal precision");
    changed.set("output_decimal_places", places);
  }
  return changed;
}

inline Json verified_stream_attempt(const Json &delivery) {
  const auto attempts = delivery["attempts"];
  check(delivery["status"].text() == "validated" && delivery["language"].text() == "cpp" &&
            delivery["specification"].is_object() && attempts.is_array() && attempts.size() != 0 &&
            delivery["file_limits"]["execution_file_bytes"].integer() == 1024 * 1024,
        "Expected a verified native stream delivery");
  const auto attempt = attempts.at(attempts.size() - 1);
  check(attempt["valid"].flag() && attempt["sanitizers"].flag() && attempt["cases"].is_integer() &&
            attempt["cases"].integer() > 0 && attempt["compilation"].is_array() &&
            attempt["compilation"].size() == 2 &&
            !required_text(attempt, "binary_sha256").empty(),
        "Missing independent stream executable validation");
  for (const auto &compilation : attempt["compilation"].items())
    check(compilation["returncode"].is_integer() && compilation["returncode"].integer() == 0,
          "Stream validation contains a failed build");
  return attempt;
}

class ProjectRevisionStore {
public:
  explicit ProjectRevisionStore(const fs::path &directory) : root(directory) {
    fs::create_directories(root / "revisions");
    fs::create_directories(root / "staged");
  }

  fs::path directory(const std::string &id) const {
    require_digest(id, "Invalid project revision identifier");
    return root / "revisions" / id;
  }

  std::string current() const { return current_pointer().revision; }

  Json open(const std::string &id) const {
    const auto dir = directory(id);
    const auto record = pinned_json(dir / "revision.json", id);
    verify(dir, record);
    return record;
  }

  std::string stage_request(const std::string &parent, const std::string &trial,
                            const Json &feedback) {
    JobLock lock(root);
    require_current(parent);
    require_digest(trial, "Invalid tried-version receipt digest");
    const auto version = open(parent);
    auto request = Json::object();
    request.set("schema", Json::string("unllm.project-revision-request/1"));
    request.set("project_sha256", version["project_sha256"]);
    request.set("parent_revision_sha256", Json::string(parent));
    request.set("base_requirements_sha256", version["artifacts"]["requirements.json"]);
    request.set("trial_sha256", Json::string(trial));
    request.set("feedback", feedback);
    const auto bytes = canonical(request), pin = sha256(bytes);
    const auto path = request_path(pin);
    fs::create_directory(path.parent_path());
    flush_job_path(root, true);
    if (fs::exists(path)) (void)open_request(pin);
    else atomic_install(path, bytes);
    return pin;
  }

  Json open_request(const std::string &pin) const {
    const auto request = pinned_json(request_path(pin), pin);
    check(request["schema"].text() == "unllm.project-revision-request/1",
          "Incompatible project revision request");
    return request;
  }

  std::string follow_up_digest(const std::string &pin) const {
    const auto path = follow_up_path(pin);
    if (!fs::exists(path)) return {};
    const auto expected = canonical(follow_up_record(pin, open_request(pin)));
    check(read_file(path, 4096) == expected,
          "Unresolved follow-up belongs to a different request or trial");
    return sha256(expected);
  }

  bool request_unresolved(const std::string &pin) const {
    return !follow_up_digest(pin).empty();
  }

  void require_stream_review(const std::string &pin, const Json &edit) const {
    const auto follow_up = follow_up_digest(pin);
    if (follow_up.empty()) {
      check(!edit.contains("follow_up_sha256"), "This request has no saved follow-up");
      return;
    }
    check(edit["follow_up_sha256"].text() == follow_up,
          "Revision request is unresolved for follow-up");
  }

  void keep_request_unresolved(const std::string &parent, const std::string &pin) {
    JobLock lock(root);
    require_current(parent);
    const auto request = open_request(pin);
    const auto version = open(parent);
    check(request["parent_revision_sha256"].text() == parent &&
              request["project_sha256"].text() == version["project_sha256"].text() &&
              request["base_requirements_sha256"].text() ==
                  version["artifacts"]["requirements.json"].text(),
          "Follow-up belongs to a different base version");
    if (request_unresolved(pin)) return;
    const auto path = follow_up_path(pin);
    fs::create_directory(path.parent_path());
    flush_job_path(root, true);
    atomic_install(path, canonical(follow_up_record(pin, request)));
  }

  std::string
  publish(const fs::path &stage, const Json &record,
          const std::string &expected,
          const std::function<void(const std::string &)> &after_seal = {}) {
    JobLock lock(root);
    const auto old = require_current(expected);
    check(record["parent_revision_sha256"].text() == expected &&
              stage.parent_path() == root / "staged" && fs::is_directory(stage),
          "Staged revision has incompatible provenance");
    if (!expected.empty() && record["artifact_profile"].text() != quick_stream_profile &&
        record["revision_request_sha256"].is_string())
      check(!request_unresolved(record["revision_request_sha256"].text()),
            "Revision request is unresolved for follow-up");
    require_parent(record, expected);
    verify(stage, record);
    const auto bytes = canonical(record), id = sha256(bytes);
    const auto intent = publication_intent(old, id);
    const auto intent_pin = save_intent(intent);
    const auto final = directory(id);
    if (fs::exists(final)) {
      open(id);
    } else {
      save(stage / "revision.json", bytes);
      flush_job_path(stage / "revision.json");
      std::set<fs::path> directories;
      for (const auto &[name, pin] : record["artifacts"].members()) {
        const auto path = stage / name;
        flush_job_path(path);
        for (auto parent = path.parent_path(); parent != stage;
             parent = parent.parent_path())
          directories.insert(parent);
      }
      for (auto it = directories.rbegin(); it != directories.rend(); ++it)
        flush_job_path(*it, true);
      flush_job_path(stage, true);
      fs::rename(stage, final);
    }
    sync_seal(final);
    if (after_seal)
      after_seal(intent_pin);
    select(pointer_bytes(id, intent["generation"].integer()));
    return id;
  }

  bool resume_publication(const std::string &intent_pin) {
    JobLock lock(root);
    const auto intent = pinned_json(intent_path(intent_pin), intent_pin);
    check(intent["schema"].text() == "unllm.project-publication/1" &&
              intent["generation"].is_integer() &&
              intent["generation"].integer() > 0 &&
              intent["parent_revision_sha256"].is_string(),
          "Incompatible publication intent");
    const auto id = required_text(intent, "revision_sha256");
    const auto parent = intent["parent_revision_sha256"].text();
    const auto before = required_text(intent, "previous_pointer_sha256");
    require_digest(before, "Invalid previous project pointer digest");
    const auto generation = intent["generation"].integer();
    const auto bytes = pointer_bytes(id, generation);
    const auto old = current_pointer();
    const bool already_active = old.sha256 == sha256(bytes);
    check(already_active || (old.sha256 == before && old.revision == parent &&
                             next_generation(old) == generation),
          "Publication intent is stale");
    const auto sealed = directory(id);
    check(fs::is_directory(sealed),
          "Verified publication candidate is not sealed");
    const auto record = open(id);
    check(record["parent_revision_sha256"].text() == parent,
          "Publication intent refers to the wrong parent");
    require_parent(record, parent);
    if (already_active) {
      flush_job_path(root, true);
      return false;
    }
    if (!parent.empty() && record["artifact_profile"].text() != quick_stream_profile &&
        record["revision_request_sha256"].is_string())
      check(!request_unresolved(record["revision_request_sha256"].text()),
            "Revision request is unresolved for follow-up");
    sync_seal(sealed);
    select(bytes);
    return true;
  }

  std::string rollback(const std::string &expected) {
    JobLock lock(root);
    const auto old = require_current(expected);
    const auto record = open(expected);
    const auto parent = required_text(record, "parent_revision_sha256");
    check(open(parent)["project_sha256"].text() ==
              record["project_sha256"].text(),
          "Rollback parent belongs to a different project");
    select(pointer_bytes(parent, next_generation(old)));
    return parent;
  }

private:
  fs::path root;
  fs::path follow_up_path(const std::string &pin) const {
    require_digest(pin, "Invalid revision request digest");
    return root / "revision-follow-ups" / (pin + ".json");
  }

  static Json follow_up_record(const std::string &pin, const Json &request) {
    auto record = Json::object();
    record.set("schema", Json::string("unllm.project-revision-follow-up/1"));
    record.set("status", Json::string("unresolved"));
    record.set("revision_request_sha256", Json::string(pin));
    record.set("parent_revision_sha256", request["parent_revision_sha256"]);
    record.set("trial_sha256", request["trial_sha256"]);
    return record;
  }

  fs::path request_path(const std::string &pin) const {
    require_digest(pin, "Invalid revision request digest");
    return root / "revision-requests" / (pin + ".json");
  }
  struct Pointer {
    std::string revision, sha256;
    std::int64_t generation = 0;
  };

  static void require_digest(const std::string &pin, const char *diagnostic) {
    check(pin.size() == 64 &&
              pin.find_first_not_of("0123456789abcdef") == std::string::npos,
          diagnostic);
  }

  Pointer current_pointer() const {
    if (!fs::exists(root / "current.json"))
      return {{}, sha256("")};
    const auto bytes = read_file(root / "current.json");
    const auto pointer = Json::parse(bytes);
    check(pointer["schema"].text() == "unllm.project-current/1" &&
              (!pointer.contains("generation") ||
               (pointer["generation"].is_integer() &&
                pointer["generation"].integer() > 0)),
          "Incompatible project pointer");
    auto id = required_text(pointer, "revision_sha256");
    require_digest(id, "Invalid active project revision identifier");
    return {std::move(id), sha256(bytes), pointer["generation"].integer()};
  }

  Pointer require_current(const std::string &expected) const {
    const auto old = current_pointer();
    check(old.revision == expected,
          "Current revision differs from the expected parent");
    return old;
  }

  static std::int64_t next_generation(const Pointer &old) {
    check(old.generation < std::numeric_limits<std::int64_t>::max(),
          "Project pointer generation is exhausted");
    return old.generation + 1;
  }

  static std::string pointer_bytes(const std::string &id,
                                   std::int64_t generation) {
    auto pointer = Json::object();
    pointer.set("schema", Json::string("unllm.project-current/1"));
    pointer.set("revision_sha256", Json::string(id));
    pointer.set("generation", Json::number(generation));
    return canonical(pointer);
  }

  void require_parent(const Json &record, const std::string &parent) const {
    const auto project = required_text(record, "project_sha256");
    if (parent.empty()) return;
    const auto base = open(parent);
    check(base["project_sha256"].text() == project,
          "Staged revision belongs to a different project");
    const auto profile = record["artifact_profile"].text();
    if (profile == file_delivery_profile || profile == quick_stream_profile) {
      const auto request_pin = required_text(record, "revision_request_sha256");
      const auto request = open_request(request_pin);
      check(request["parent_revision_sha256"].text() == parent &&
                request["project_sha256"].text() == project &&
                request["base_requirements_sha256"].text() ==
                    base["artifacts"]["requirements.json"].text(),
            "Revision request belongs to a different base version");
      if (profile == quick_stream_profile) {
        const auto specification = Json::parse(read_file(directory(parent) / "requirements.json"));
        const auto edit = record["goal_delta"];
        require_stream_review(request_pin, edit);
        check(base["artifact_profile"].text() == quick_stream_profile &&
                  request["feedback"]["kind"].text() == "change" &&
                  digest(apply_stream_edit(specification, edit, request_pin)) ==
                      record["artifacts"]["requirements.json"].text(),
              "Stream revision changes more than the confirmed output");
      }
    }
  }

  static Json publication_intent(const Pointer &old, const std::string &id) {
    auto intent = Json::object();
    intent.set("schema", Json::string("unllm.project-publication/1"));
    intent.set("generation", Json::number(next_generation(old)));
    intent.set("parent_revision_sha256", Json::string(old.revision));
    intent.set("revision_sha256", Json::string(id));
    intent.set("previous_pointer_sha256", Json::string(old.sha256));
    return intent;
  }

  fs::path intent_path(const std::string &pin) const {
    require_digest(pin, "Invalid publication intent digest");
    return root / "publications" / (pin + ".json");
  }

  std::string save_intent(const Json &intent) const {
    const auto bytes = canonical(intent), pin = sha256(bytes);
    const auto target = intent_path(pin);
    fs::create_directory(target.parent_path());
    flush_job_path(root, true);
    if (fs::exists(target)) {
      pinned_json(target, pin);
      flush_job_path(target.parent_path(), true);
    } else {
      atomic_install(target, bytes);
    }
    return pin;
  }

  void sync_seal(const fs::path &sealed) const {
    flush_job_path(sealed, true);
    flush_job_path(sealed.parent_path(), true);
    flush_job_path(root / "staged", true);
  }

  void select(const std::string &bytes) const {
    atomic_install(root / "current.json", bytes);
  }

  static void atomic_install(const fs::path &target, const std::string &bytes) {
    const auto stage =
        target.parent_path() / (target.filename().string() + ".pending");
    save(stage, bytes);
    flush_job_path(stage);
    fs::rename(stage, target);
    flush_job_path(target.parent_path(), true);
  }

  static void verify(const fs::path &dir, const Json &record) {
    check(record["schema"].text() == "unllm.project-revision/1",
          "Incompatible project revision");
    const auto artifacts = record["artifacts"];
    const auto profile = record["artifact_profile"].text();
    check(!record.contains("artifact_profile") || profile == file_delivery_profile ||
              profile == quick_stream_profile,
          "Unsupported revision artifact profile");
    const auto file_delivery = profile == file_delivery_profile;
    const auto stream_delivery = profile == quick_stream_profile;
    Args required{"requirements.json", "emission.json", "project/program",
                  "verification.json"};
    if (file_delivery)
      required.insert(required.end(), {"project/main.cpp", "project/component.hpp",
          "project/link-packages.json", "delivery.json", "score.json"});
    else if (stream_delivery) {
      required.insert(required.end(), {"request.txt", "delivery.json", "project/main.cpp"});
      if (!record["parent_revision_sha256"].text().empty()) required.push_back("regression.json");
    }
    else
      required.insert(required.end(), {"project/materialization.json",
          "project/source-map.json", "project/objects.json"});
    for (const auto &name : required)
      check(artifacts[name].is_string(), "Missing revision artifact: " + name);
    for (const auto &[name, pin] : artifacts.members()) {
      const fs::path relative(name);
      check(!relative.is_absolute() &&
                relative.lexically_normal() == relative && !relative.empty() &&
                *relative.begin() != "..",
            "Invalid revision artifact path");
      const auto path = dir / relative;
      check(fs::is_regular_file(path), "Missing revision artifact: " + name);
      check(fs::canonical(path) == dir / relative &&
                sha256(read_file(path)) == pin.text(),
            "Revision artifact changed: " + name);
    }
    const auto verification = Json::parse(read_file(dir / "verification.json"));
    check(verification["status"].text() == "passed" &&
              verification["binary_sha256"].text() ==
                  artifacts["project/program"].text(),
          "Revision is not independently verified");
    if (file_delivery) {
      const auto delivery = Json::parse(read_file(dir / "delivery.json"));
      const auto score = Json::parse(read_file(dir / "score.json"));
      const auto task = Json::parse(read_file(dir / "requirements.json"));
      const auto plan = Json::parse(read_file(dir / "emission.json"))["providers"];
      check(task["version"].text() == "unllm.semantic-task/1" &&
                delivery["status"].text() == "built" &&
                delivery["route"].text() == "confirmed_file_goal" &&
                delivery["task_bytes_sha256"].text() == artifacts["requirements.json"].text() &&
                delivery["program_sha256"].text() == artifacts["project/program"].text() &&
                plan.is_array() && plan.size() == 1 && plan.at(0)["status"].text() == "complete" &&
                sha256(plan.at(0)["source"].text()) == artifacts["project/component.hpp"].text() &&
                canonical(plan.at(0)["plan"]["steps"]) == canonical(delivery["plan"]) &&
                verification["score_sha256"].text() == artifacts["score.json"].text() &&
                score["executed"].is_integer() && score["passed"].is_integer() &&
                score["cases"].is_array() && score["cases"].size() > 0 &&
                score["cases"].size() == static_cast<std::size_t>(score["executed"].integer()) &&
                score["passed"].integer() == score["executed"].integer(),
            "File delivery record or verification does not match its artifacts");
      for (const auto &result : score["cases"].items())
        check(result["passed"].flag() && !result["launcher_error"].flag(),
              "File delivery score contains a failed case");
    }
    if (stream_delivery) {
      const auto delivery = Json::parse(read_file(dir / "delivery.json"));
      const auto emission = Json::parse(read_file(dir / "emission.json"));
      const auto attempt = verified_stream_attempt(delivery);
      const auto specification = canonical(delivery["specification"]);
      check(attempt["binary_sha256"].text() == artifacts["project/program"].text() &&
                sha256(specification) == artifacts["requirements.json"].text() &&
                delivery["source_sha256"]["program.cpp"].text() == artifacts["project/main.cpp"].text() &&
                verification["request_sha256"].text() == artifacts["request.txt"].text() &&
                verification["delivery_sha256"].text() == artifacts["delivery.json"].text() &&
                verification["cases"].integer() == attempt["cases"].integer(),
            "Stream delivery record differs from the verified program, request or specification");
      for (const auto *key : {"status", "job", "source", "source_sha256", "specification",
                              "emitted_specification", "attempts", "file_limits"})
        check(canonical(emission[key]) == canonical(delivery[key]),
              std::string("Stream runtime report differs from the native job: ") + key);
      if (!record["parent_revision_sha256"].text().empty()) {
        const auto regression = Json::parse(read_file(dir / "regression.json"));
        check(regression["schema"].text() == "unllm.stream-revision-regression/1" &&
                  regression["parent_revision_sha256"].text() == record["parent_revision_sha256"].text() &&
                  regression["revision_request_sha256"].text() == record["revision_request_sha256"].text() &&
                  regression["child_program_sha256"].text() == artifacts["project/program"].text() &&
                  regression["parent_matches_original"].flag() &&
                  regression["parent_matches_revision"].is_boolean() &&
                  !regression["parent_matches_revision"].flag() &&
                  regression["child_matches_revision"].flag(),
              "Stream revision has no passing replay of its retained trial");
      }
    }
    const auto emission_key = "project/emission-ledger.json";
    check(artifacts.contains(emission_key) ==
                  verification.contains("emission_ledger_sha256") &&
              (!artifacts.contains(emission_key) ||
               artifacts[emission_key].text() ==
                   verification["emission_ledger_sha256"].text()),
          "Revision verification refers to different emission evidence");
  }
};
} // namespace v5
