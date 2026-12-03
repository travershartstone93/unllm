#include "algorithm_goal.h"
#include "file_format_proposals.h"
#include "file_request_grounding.h"
#include "file_run_review.h"
#include "goal_citation_validation.h"
#include "goal_draft_review.h"
#include "goal_guidance.h"
#include "semantic_task.h"
#include "source_words.h"
#include "unllm/symbolic/dashboard_project.h"
#include "unllm/symbolic/sentences.h"

#include <algorithm>
#include <map>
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

struct Clause {
  std::size_t first, end;
  SourceSpan bytes;
};

std::vector<Clause> request_clauses(const std::string &request, const SourceWords &words) {
  std::vector<Clause> clauses;
  const auto &spans = words.spans();
  std::size_t next = 0;
  for (const auto end : sentence_ends(request)) {
    const auto first = next;
    while (next < spans.size() && spans[next].end <= end) ++next;
    if (first != next)
      clauses.push_back({first, next, {spans[first].begin, spans[next - 1].end}});
  }
  require(!clauses.empty() && next == spans.size(), "Expected indexed request content");
  require(clauses.size() <= experiment::goal_requirement_limit, "Too many request spans");
  return clauses;
}

std::map<std::string, std::string> check_file_clause_coverage(
    const std::string &request, const Json &located, Json &blockers) {
  const SourceWords words(request);
  std::map<std::string, std::string> source_clauses;
  for (const auto &clause : request_clauses(request, words)) {
    std::vector<SourceSpan> contained;
    const auto text = words.text(clause.bytes);
    for (const auto &[id, span] : located.members()) {
      const auto begin = std::size_t(span["begin"].integer());
      const auto end = std::size_t(span["end"].integer());
      if (begin >= clause.bytes.begin && end <= clause.bytes.end) {
        contained.push_back({begin, end});
        source_clauses.emplace(id, text);
      }
    }
    // Each cited piece must belong to this clause. Check its visible tokens,
    // leaving the original citation checker in charge of quote boundaries.
    const auto &tokens = words.spans();
    for (auto i = clause.first; i < clause.end; ++i) {
      const auto token = tokens[i];
      if (std::ranges::any_of(contained, [&](const SourceSpan &span) {
            return span.begin <= token.begin && span.end >= token.end;
          }))
        continue;
      blocker(blockers, "source_clause_coverage", text);
      break;
    }
  }
  return source_clauses;
}

void admit(const Json &goal, const Json &intent) {
  if (goal["version"].text() == v5::semantic_task_schema) {
    v5::validate_semantic_envelope(goal);
    require(v5::semantic_ports_resolved(goal), "Resolve semantic port units before approval");
    const auto identity = v5::admitted_identity(goal);
    require(!identity.null(), "Expected confirmed typed obligations for the semantic task");
    std::set<std::string> declared;
    for (const auto *list : {"requirements", "derived"})
      for (const auto &obligation : intent[list].items())
        declared.insert(required_text(obligation, "id"));
    for (const auto &id : identity["obligation_ids"].items())
      require(declared.erase(id.text()) == 1,
              "Semantic task obligations must match the draft obligations");
    require(declared.empty(), "Semantic task obligations must match the draft obligations");
  } else if (is_simulated_dashboard_goal(goal))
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

void check_origin(const Json &origin) {
  fields_only(origin, {"kind", "question_id", "descriptor_sha256"});
  require(origin["kind"].text() == "explicit_answer", "Unknown field evidence origin");
  required_text(origin, "question_id");
  const auto pin = required_text(origin, "descriptor_sha256");
  require(pin.size() == 64 && pin.find_first_not_of("0123456789abcdef") == std::string::npos,
          "Expected a question descriptor digest");
}

bool condition_literal(const Json &value) {
  return value.is_string() || value.is_integer() || value.is_boolean();
}

void check_condition(const Json &draft, const Json &entry, Json &blockers) {
  const auto condition = entry["condition"], when = condition["when"];
  fields_only(condition, {"parent", "path", "when", "otherwise"});
  fields_only(when, {"path", "equals"});
  experiment::check_field_path(condition["path"]);
  experiment::check_field_path(when["path"]);
  auto id = required_text(entry, "id"), question = required_text(entry, "question");
  require(required_text(condition, "parent") != question &&
              canonical(condition["path"]) != canonical(when["path"]) &&
              condition_literal(when["equals"]) && condition_literal(condition["otherwise"]) &&
              draft["guidance_revision"].is_integer(),
          "Invalid conditional field or revision");
  if (entry.contains("previous_answer")) {
    const auto previous = entry["previous_answer"];
    fields_only(previous, {"value", "origin"});
    check_origin(previous["origin"]);
    require(condition_literal(previous["value"]) &&
                previous["origin"]["question_id"].text() == question,
            "Invalid prior answer evidence for " + id);
  }
  const auto goal = draft["native_goal"];
  const auto state = experiment::branch_state(goal, condition);
  const auto status = entry["status"].text();
  if (status == "unresolved") {
    const auto path = condition["path"];
    if (experiment::field_parent(goal, path).contains(path.at(path.size() - 1).text()))
      blocker(blockers, "conditional_field_already_set", id);
    return;
  }
  const auto binding = entry["bindings"];
  require(binding.is_array() && binding.size() == 1 &&
              canonical(binding.at(0)["path"]) == canonical(condition["path"]),
          "A conditional decision needs its exact field binding");
  if (status == "mapped") {
    require(entry["origin"]["question_id"].text() == question,
            "A conditional answer needs its question origin");
    if (state != experiment::Branch::active)
      blocker(blockers, "inapplicable_answer", id);
  } else if (state != experiment::Branch::inactive ||
             canonical(binding.at(0)["value"]) != canonical(condition["otherwise"])) {
    blocker(blockers, "invalid_inactive_branch", id);
  }
}

void inspect_decisions(const Json &draft, const Json &citations,
                       const std::map<std::string, std::string> &source_clauses, Json &blockers) {
  std::set<std::string> pending, links, file_sources;
  std::set<std::string> reviewed_scopes;
  std::map<std::string, Json> cited_sources;
  std::map<std::string, std::string> single_parents;
  const auto goal = draft["native_goal"], intent = draft["goal"];
  const bool scoped_run = experiment::needs_scoped_run_review(draft, citations["locations"]);
  if (goal["version"].text() == v5::semantic_task_schema) {
    for (const auto &source : intent["requirements"].items()) {
      const auto id = source["id"].text();
      file_sources.insert(id);
      if (citations["locations"].contains(id)) cited_sources.emplace(id, source);
    }
    for (const auto &derived : intent["derived"].items()) {
      const auto from = derived["from"];
      if (from.size() == 1) single_parents.emplace(derived["id"].text(), from.at(0).text());
    }
  }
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
    const bool conditional = entry.contains("condition");
    const bool amended = status == "amended";
    const auto found_source = cited_sources.find(id);
    const auto scoped_path = scoped_run && found_source != cited_sources.end()
        ? experiment::delimiter_scope_path(found_source->second["quote"].text()) : nullptr;
    const auto whole_clause = source_clauses.find(id);
    const auto scoped = scoped_path && whole_clause != source_clauses.end() &&
                        found_source->second["quote"].text() == whole_clause->second
        ? experiment::scoped_eof_action(whole_clause->second, scoped_path)
        : experiment::ScopedEofAction{};
    const auto conflict = found_source == cited_sources.end()
        ? Json{} : experiment::run_eof_conflict(goal, found_source->second, scoped_path, scoped.policy);
    if (scoped_path) {
      if (scoped.policy.empty()) {
        auto issue = Json::object();
        issue.set("kind", Json::string(scoped.condition_supported
            ? "run_eof_action_unverified" : "run_eof_condition_unverified"));
        issue.set("source_id", entry["id"]);
        issue.set("path", Json::parse(scoped_path));
        const auto quote = whole_clause == source_clauses.end()
            ? found_source->second["quote"].text() : whole_clause->second;
        issue.set("source_quote", Json::string(quote));
        issue.set("detail", Json::string(id +
            (scoped.condition_supported ? ": The requested EOF action is unresolved. "
                                        : ": The full delimiter condition is unresolved. ") +
            quote));
        blockers.push(issue);
      }
      const auto bindings = entry["bindings"].items();
      if (!std::ranges::any_of(bindings, [&](const Json &binding) {
            return canonical(binding["path"]) == scoped_path;
          })) {
        auto issue = Json::object();
        issue.set("kind", Json::string("run_eof_scope_required"));
        issue.set("source_id", entry["id"]);
        issue.set("path", Json::parse(scoped_path));
        issue.set("detail", Json::string(id + ": Review the EOF rule " +
            (std::string_view(scoped_path) == experiment::after_delimiter_eof_path
                ? "after at least one delimiter." : "when no delimiter appeared.")));
        blockers.push(issue);
      } else if (!scoped.policy.empty()) {
        reviewed_scopes.insert(scoped_path);
      }
    }
    if (!conflict.null() && !amended) {
      auto issue = Json::object();
      issue.set("kind", Json::string(experiment::run_eof_issue));
      issue.set("detail", Json::string(id + ": The cited clause requires " +
          conflict["original"].text() + ", but the EOF answer is " + conflict["replacement"].text() +
          ". Revise the answer or amend this clause explicitly."));
      issue.set("amendment", conflict);
      blockers.push(issue);
    }
    if (conditional) {
      require(status == "unresolved" || status == "mapped" || status == "inactive",
              "Unknown conditional decision state");
      check_condition(draft, entry, blockers);
    }
    if (status == "unresolved" || status == "unsupported") {
      if (conditional) {
        fields_only(entry, {"id", "status", "reason", "question", "condition",
                            "previous_answer"});
      } else if (status == "unresolved") {
        fields_only(entry, {"id", "status", "reason", "question"});
        if (entry.contains("question")) required_text(entry, "question");
      } else {
        fields_only(entry, {"id", "status", "reason"});
      }
      blocker(blockers, status, id + ": " + required_text(entry, "reason"));
      continue;
    }
    require(!amended || (!conditional && found_source != cited_sources.end()),
            "Only a cited source clause can carry a run-policy amendment");
    require(status == "mapped" || amended || (conditional && status == "inactive"),
            "Unknown obligation decision: " + status);
    if (conditional)
      fields_only(entry, {"id", "status", "bindings", "origin", "question", "condition",
                          "previous_answer"});
    else if (amended)
      fields_only(entry, {"id", "status", "bindings", "amendment"});
    else
      fields_only(entry, {"id", "status", "bindings", "origin"});
    if (status == "inactive") require(!entry.contains("origin"), "Inactive field has an active origin");
    if (entry.contains("origin")) check_origin(entry["origin"]);
    const auto bindings = entry["bindings"];
    require(bindings.is_array() && bindings.size() && bindings.size() <= 32,
            "Mapped obligation needs at least one bounded field link");
    std::set<std::string> mapped;
    auto source_id = id;
    // Citation validation has already established that this graph is acyclic.
    for (auto parent = single_parents.find(source_id); parent != single_parents.end();
         parent = single_parents.find(source_id))
      source_id = parent->second;
    const auto citation = cited_sources.find(source_id);
    for (const auto &link : bindings.items()) {
      fields_only(link, {"path", "value"});
      auto path = field_link(goal, link);
      require(mapped.insert(path).second, "Repeated field link: " + path);
      links.insert(path);
      if (citation != cited_sources.end() &&
          experiment::file_format_source_conflicts(citation->second["quote"].text(), link["path"])) {
        auto issue = Json::object();
        const auto source = citation->second["id"];
        issue.set("kind", Json::string(experiment::format_source_direction_issue));
        issue.set("detail", Json::string(source.text() + " explicitly describes the opposite file direction for " +
                                        link["path"].at(0).text()));
        issue.set("obligation_id", entry["id"]);
        issue.set("source_id", source);
        issue.set("path", link["path"]);
        blockers.push(issue);
      }
    }
    if (amended && (conflict.null() || canonical(conflict) != canonical(entry["amendment"]) ||
                    !experiment::covers_run_amendment(conflict, mapped)))
      blocker(blockers, "invalid_run_eof_amendment",
              id + ": The saved amendment differs from this source or the current EOF answer.");
    if (file_sources.contains(id) && std::ranges::all_of(bindings.items(), [](const Json &binding) {
          const auto root = binding["path"].at(0).text();
          return root == "version" || root == "admission";
        }))
      blocker(blockers, "unreviewed_clause", id + ": Review a file fact that covers the clause");
  }
  if (experiment::has_scoped_eof(goal) &&
      (!reviewed_scopes.contains(experiment::after_delimiter_eof_path) ||
       !reviewed_scopes.contains(experiment::without_delimiter_eof_path)))
    blocker(blockers, "unreviewed_run_eof_scopes", "Review a cited action for each delimiter condition.");
  for (const auto &id : pending) blocker(blockers, "unassessed_obligation", id);
  for (const auto &assumption : assumptions.items()) {
    fields_only(assumption, {"path", "value", "reason"});
    required_text(assumption, "reason");
    auto field = field_link(goal, assumption);
    // Explicit profile selection may also be cited when reviewing a source.
    require(links.insert(field).second ||
                (field == R"(["version"])" && goal["version"].text() == v5::semantic_task_schema &&
                 assumption["reason"].text() == experiment::file_profile_selection),
            "Conflicting field evidence: " + field);
  }
  if (goal.is_object()) check_coverage(goal, Json::array(), links, blockers);
}

} // namespace

Json unllm::native::experiment::draft_from_request(const std::string &request) {
  require(request.size() <= goal_request_byte_limit, "Request exceeds citation budget");
  require(request.find('\0') == std::string::npos, "NUL in request");
  const SourceWords words(request);
  auto requirements = Json::array(), decisions = Json::array();
  for (const auto &clause : request_clauses(request, words)) {
    const auto id = Json::string("S" + std::to_string(requirements.size() + 1));
    const auto text = Json::string(words.text(clause.bytes));
    auto reference = Json::array();
    reference.push(Json::number(clause.first + 1));
    reference.push(Json::number(clause.end));
    auto requirement = Json::object();
    requirement.set("id", id);
    requirement.set("text", text);
    requirement.set("quote", text);
    requirement.set("words", reference);
    requirements.push(requirement);

    auto decision = Json::object();
    decision.set("id", id);
    decision.set("status", Json::string("unresolved"));
    decision.set("reason", Json::string("Source text needs a reviewed native mapping"));
    decisions.push(decision);
  }
  auto goal = Json::object();
  goal.set("version", Json::number(1));
  goal.set("kind", Json::string("application_goal"));
  goal.set("requirements", requirements);
  goal.set("derived", Json::array());
  auto draft = Json::object();
  draft.set("schema", Json::string(application_draft_schema));
  draft.set("request", Json::string(request));
  draft.set("goal", goal);
  draft.set("native_goal", Json::object());
  draft.set("decisions", decisions);
  draft.set("assumptions", Json::array());
  draft.set("guidance_revision", Json::number(0));
  return draft;
}

Json unllm::native::experiment::review_draft(const Json &draft) {
  fields_only(draft, {"schema", "request", "goal", "native_goal",
                      "decisions", "assumptions", "guidance_revision"});
  require(draft["schema"].text() == application_draft_schema,
          std::string("Expected ") + application_draft_schema);
  if (draft.contains("guidance_revision"))
    require(draft["guidance_revision"].is_integer() && draft["guidance_revision"].integer() >= 0,
            "Invalid guidance revision");
  const auto intent = draft["goal"];
  fields_only(intent, {"version", "kind", "requirements", "derived"});
  auto input = Json::object();
  input.set("request", draft["request"]);
  input.set("goal", intent);
  auto citations = check_citations(input);
  auto blockers = Json::array();
  if (citations["status"].text() != "located")
    blocker(blockers, "source_coverage", citations["status"].text());
  std::map<std::string, std::string> source_clauses;
  if (draft["native_goal"]["version"].text() == v5::semantic_task_schema)
    source_clauses = check_file_clause_coverage(input["request"].text(), citations["locations"], blockers);
  inspect_decisions(draft, citations, source_clauses, blockers);
  check_grounded_file_review(draft, blockers);
  try {
    admit(draft["native_goal"], intent);
    const auto native = draft["native_goal"];
    if (native["version"].text() == v5::semantic_task_schema) {
      auto check_confirmed_links = [&](const v5::ConfirmedField &field, const char *scope) {
        std::set<std::string> declared, mapped;
        for (const auto &id : native["admission"][field.obligations].items())
          declared.insert(id.text());
        for (const auto &id : v5::confirmed_field_obligations(draft["decisions"], field).items())
          mapped.insert(id.text());
        require(declared == mapped,
                "Confirmed " + std::string(scope) + field.key +
                    " obligations differ from the reviewed links");
      };
      for (const auto &field : v5::confirmed_input_fields) check_confirmed_links(field, "input ");
      check_confirmed_links(v5::output_write_failure, "output ");
      check_confirmed_links(v5::output_replacement, "output ");
      check_confirmed_links(v5::output_record_termination, "output ");
      check_confirmed_links(v5::output_order, "output ");
      check_confirmed_links(v5::excluded_build_package, "");
      check_confirmed_links(v5::file_operation, "file ");
      check_confirmed_links(v5::record_preprocess, "file ");
      check_confirmed_links(v5::result_record_stream, "file ");
    }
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

Json unllm::native::experiment::decide_draft(const Json &draft,
                                            const ReadSubmission &read_approval) {
  const auto review = review_draft(draft);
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
  if (!read_approval) return finish("review_ready");
  try {
    const auto approval = read_approval();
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
