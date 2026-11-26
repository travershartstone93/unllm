// H5b draft admission pilot for two existing native goal profiles.
#include "algorithm_goal.h"
#include "goal_citation_validation.h"
#include "goal_guidance.h"
#include "unllm/symbolic/dashboard_project.h"

#include <iostream>
#include <set>

using namespace unllm::native;
namespace {
void require(bool condition, const std::string &message) {
  if (!condition) throw Unsupported(message);
}

void blocker(Json &blockers, const std::string &kind, const std::string &detail) {
  auto entry = Json::object();
  entry.set("kind", Json::string(kind));
  entry.set("detail", Json::string(detail));
  blockers.push(entry);
}

void admit(const Json &goal) {
  if (is_simulated_dashboard_goal(goal))
    admit_dashboard(goal, DashboardTarget::simulated);
  else if (goal["program"].text() == "algorithm_goal")
    admit_algorithm_goal(goal);
  else
    throw Unsupported("No supported native goal profile selected");
}

std::string field_link(const Json &goal, const Json &link) {
  const auto path = link["path"];
  require(path.is_array() && path.size() && path.size() <= 8,
          "A field link needs a bounded path of object keys");
  auto leaf = goal;
  for (const auto &key : path.items()) {
    auto name = key.text();
    require(key.is_string() && !name.empty() && name.find('\0') == std::string::npos &&
                leaf.contains(name),
            "Field link targets a missing field: " + canonical(path));
    leaf = leaf[name];
  }
  require(!leaf.is_object() && !leaf.null() && link.contains("value") &&
              canonical(leaf) == canonical(link["value"]),
          "Field link needs the exact proposed leaf value: " + canonical(path));
  return canonical(path);
}

void check_coverage(const Json &goal, const Json &path,
                    const std::set<std::string> &links, Json &blockers) {
  for (const auto &[name, value] : goal.members()) {
    if (path.size() == 0 && (name == "program" || name == "schema")) continue;
    auto child = path.clone();
    child.push(Json::string(name));
    if (value.is_object()) {
      check_coverage(value, child, links, blockers);
    } else {
      auto key = canonical(child);
      if (!links.contains(key)) blocker(blockers, "unreviewed_field", key);
    }
  }
}

void inspect_decisions(const Json &draft, Json &blockers) {
  std::set<std::string> pending, links;
  const auto goal = draft["native_goal"], intent = draft["goal"];
  for (const auto *list : {"requirements", "derived"})
    for (const auto &item : intent[list].items())
      pending.insert(item["id"].text());

  const auto decisions = draft["decisions"], assumptions = draft["assumptions"];
  require(decisions.is_array() && decisions.size() <= 256 &&
              assumptions.is_array() && assumptions.size() <= 128,
          "Invalid or oversized draft decisions or assumptions");
  for (const auto &entry : decisions.items()) {
    auto id = required_text(entry, "id");
    require(pending.erase(id) == 1, "Unknown or repeated obligation: " + id);
    auto status = required_text(entry, "status");
    if (status == "unresolved" || status == "unsupported") {
      if (status == "unresolved") {
        fields_only(entry, {"id", "status", "reason", "question"});
        if (entry.contains("question")) required_text(entry, "question");
      } else {
        fields_only(entry, {"id", "status", "reason"});
      }
      blocker(blockers, status, id + ": " + required_text(entry, "reason"));
      continue;
    }
    require(status == "mapped", "Unknown obligation decision: " + status);
    fields_only(entry, {"id", "status", "bindings", "origin"});
    if (entry.contains("origin")) {
      const auto origin = entry["origin"];
      fields_only(origin, {"kind", "question_id", "descriptor_sha256"});
      require(origin["kind"].text() == "explicit_answer",
              "Unknown field evidence origin");
      required_text(origin, "question_id");
      const auto pin = required_text(origin, "descriptor_sha256");
      require(pin.size() == 64 && pin.find_first_not_of("0123456789abcdef") == std::string::npos,
              "Expected a question descriptor digest");
    }
    const auto bindings = entry["bindings"];
    require(bindings.is_array() && bindings.size() && bindings.size() <= 32,
            "Mapped obligation needs at least one bounded field link");
    std::set<std::string> mapped;
    for (const auto &link : bindings.items()) {
      fields_only(link, {"path", "value"});
      auto path = field_link(goal, link);
      require(mapped.insert(path).second, "Repeated field link: " + path);
      links.insert(path);
    }
  }
  for (const auto &id : pending) blocker(blockers, "unassessed_obligation", id);
  for (const auto &assumption : assumptions.items()) {
    fields_only(assumption, {"path", "value", "reason"});
    required_text(assumption, "reason");
    auto field = field_link(goal, assumption);
    require(links.insert(field).second, "Conflicting field evidence: " + field);
  }
  if (goal.is_object()) check_coverage(goal, Json::array(), links, blockers);
}

} // namespace

Json unllm::native::experiment::review_draft(const Json &draft) {
  fields_only(draft, {"schema", "request", "goal", "native_goal",
                      "decisions", "assumptions"});
  require(draft["schema"].text() == "unllm.application-draft/1",
          "Expected unllm.application-draft/1");
  const auto intent = draft["goal"];
  fields_only(intent, {"version", "kind", "requirements", "derived"});
  auto input = Json::object();
  input.set("request", draft["request"]);
  input.set("goal", intent);
  auto citations = check_citations(input);
  auto blockers = Json::array();
  if (citations["status"].text() != "located")
    blocker(blockers, "source_coverage", citations["status"].text());
  inspect_decisions(draft, blockers);
  try {
    admit(draft["native_goal"]);
  } catch (const Unsupported &error) {
    blocker(blockers, "native_goal", error.what());
  }
  auto review = Json::object();
  review.set("schema", Json::string("unllm.application-draft-review/1"));
  review.set("language", Json::string("cpp"));
  review.set("draft", draft);
  review.set("citations", citations);
  review.set("blockers", blockers);
  return review;
}

namespace {
Json inspect(const Json &draft, const char *approval_path) {
  const auto review = experiment::review_draft(draft);
  auto pin = digest(review);
  auto out = Json::object();
  out.set("schema", Json::string("unllm.application-draft-decision/1"));
  out.set("review", review);
  out.set("review_sha256", Json::string(pin));
  auto finish = [&](const std::string &status) {
    out.set("status", Json::string(status));
    return out;
  };
  if (review["blockers"].size()) return finish("blocked");
  if (!approval_path) return finish("review_ready");
  try {
    auto approval = Json::parse(read_file(approval_path, 4096));
    fields_only(approval, {"review_sha256", "approve"});
    require(required_text(approval, "review_sha256") == pin &&
                approval["approve"].is_boolean(),
            "Expected a Boolean approval of this exact review");
    if (!approval["approve"].flag()) return finish("declined");
    out.set("approval_sha256", Json::string(digest(approval)));
  } catch (const std::exception &error) {
    out.set("reason", Json::string(error.what()));
    return finish("invalid_approval");
  }
  const auto frozen = draft["native_goal"];
  out.set("frozen_goal", frozen);
  out.set("frozen_goal_sha256", Json::string(digest(frozen)));
  return finish("approved");
}
} // namespace

int main(int argc, char **argv) try {
  if (argc >= 2 && std::string_view(argv[1]) == "--guide") {
    if (argc != 4 && argc != 5)
      throw Unsupported("usage: v5-goal-draft --guide QUESTIONS.json DRAFT.json [ANSWER.json]");
    const auto registry = Json::parse(read_file(argv[2], 65536));
    const auto draft = Json::parse(read_file(argv[3], 512 * 1024));
    std::cout << canonical(experiment::guide_draft(
        registry, draft, argc == 5 ? argv[4] : nullptr)) << '\n';
    return 0;
  }
  if (argc != 2 && argc != 3)
    throw Unsupported("usage: v5-goal-draft DRAFT.json [APPROVAL.json]");
  const auto draft = Json::parse(read_file(argv[1], 512 * 1024));
  std::cout << canonical(inspect(draft, argc == 3 ? argv[2] : nullptr)) << '\n';
  return 0;
} catch (const std::exception &error) {
  auto out = Json::object();
  out.set("status", Json::string("invalid_draft"));
  out.set("reason", Json::string(error.what()));
  std::cout << canonical(out) << '\n';
  return 2;
}
