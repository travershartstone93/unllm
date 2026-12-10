#include "goal_guidance.h"
#include "file_format_proposals.h"
#include "file_run_review.h"
#include "semantic_task.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace unllm::native::experiment {
namespace {
void require(bool condition, const std::string &message) {
  if (!condition) throw Unsupported(message);
}
} // namespace

void check_field_path(const Json &path) {
  require(path.is_array() && path.size() && path.size() <= 8,
          "Question needs a bounded field path");
  for (const auto &key : path.items())
    require(key.is_string() && !key.text().empty() &&
                key.text().find('\0') == std::string::npos,
            "Invalid question field path");
  auto top = path.at(0).text();
  require(top != "schema" && top != "program" && top != "outcome" && top != "version",
          "A question cannot change the native profile");
}

Json field_parent(Json goal, const Json &path) {
  for (std::size_t i = 0; i + 1 < path.size(); ++i)
    goal = goal[path.at(i).text()];
  return goal;
}

Branch branch_state(const Json &goal, const Json &condition) {
  const auto match = condition["when"];
  const auto path = match["path"];
  const auto value = field_parent(goal, path)[path.at(path.size() - 1).text()];
  if (value.null()) return Branch::pending;
  return canonical(value) == canonical(match["equals"]) ? Branch::active : Branch::inactive;
}

namespace {
Json answer_value(const Json &answer, const Json &domain);

void check_domain(const Json &value, const Json &domain) {
  auto answer = Json::object();
  answer.set("value", value);
  if (domain.contains("unit")) answer.set("unit", domain["unit"]);
  (void)answer_value(answer, domain);
}

bool overlaps(const Json &a, const Json &b) {
  for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
    if (a.at(i).text() != b.at(i).text()) return false;
  return true;
}

bool file_descriptor(const Json &descriptor) {
  return descriptor["profile"]["version"].text() == v5::semantic_task_schema;
}

bool file_field(const Json &path) {
  if (v5::file_operation_field(path)) return true;
  if (canonical(path) == v5::output_replacement.path) return true;
  if (canonical(path) == v5::output_record_termination.path) return true;
  const auto first = path.at(0).text(), last = path.at(path.size() - 1).text();
  if (path.size() == 1)
    return first == "input_type" || first == "output_type" || first == v5::excluded_build_package.key;
  if (path.size() == 2 && first == "input" &&
      std::ranges::any_of(v5::confirmed_input_fields, [&](const auto &field) {
        return last == field.key;
      }))
    return true;
  return path.size() == 2 && (first == "input" || first == "output") &&
         (last == "port" || last == "role" || last == "unit" || last == "cardinality");
}

bool run_threshold_field(const Json &path) {
  return v5::run_operation_field(path) && path.size() == 3 &&
         path.at(2).text() == "threshold_int64";
}

std::map<std::string, Json> descriptors(const Json &registry) {
  fields_only(registry, {"schema", "questions"});
  const auto entries = registry["questions"];
  require(registry["schema"].text() == "unllm.goal-questions/1" &&
              entries.is_array() && entries.size() && entries.size() <= 32,
          "Expected a bounded question registry");
  std::map<std::string, Json> result;
  for (const auto &entry : entries.items()) {
    fields_only(entry, {"id", "version", "profile", "path", "prompt", "help",
                        "widget", "required", "answer", "condition"});
    const auto id = required_text(entry, "id");
    require(result.emplace(id, entry).second, "Duplicate question: " + id);
    require(entry["version"].is_integer() && entry["version"].integer() == 1 &&
                entry["required"].is_boolean() && entry["required"].flag(),
            "Unsupported question version or requiredness: " + id);
    required_text(entry, "prompt");
    required_text(entry, "help");
    const auto profile = entry["profile"];
    fields_only(profile, {"schema", "program", "outcome", "version"});
    require(profile.size() == 1, "Expected one native profile selector");
    required_text(profile, profile.members().front().first);
    check_field_path(entry["path"]);
    if (profile.contains("version"))
      require(file_descriptor(entry) && file_field(entry["path"]) &&
                  !entry.contains("condition"),
              "Expected an unconditional semantic file field");

    const auto widget = required_text(entry, "widget");
    const auto answer = entry["answer"];
    auto type = required_text(answer, "type");
    if (file_descriptor(entry)) {
      const auto path = entry["path"];
      const bool literal = canonical(path) == v5::excluded_build_package.path || run_threshold_field(path);
      require(canonical(path) == R"(["operation","results"])" ? type == "ordered_positions"
                  : literal ? type == "text" : type == "enum",
              "Unexpected answer type for the semantic file field");
    }
    if (type == "integer") {
      fields_only(answer, {"type", "unit", "minimum"});
      required_text(answer, "unit");
      require(widget == "duration" && answer["minimum"].is_integer(),
              "Expected an integer duration and its minimum");
    } else if (type == "enum") {
      fields_only(answer, {"type", "options"});
      const auto options = answer["options"];
      require(widget == "select" && options.is_array() && options.size() &&
                  options.size() <= 32,
              "Expected selectable options");
      std::set<std::string> values;
      for (const auto &option : options.items()) {
        fields_only(option, {"value", "label"});
        require(values.insert(required_text(option, "value")).second,
                "Duplicate question option");
        required_text(option, "label");
      }
    } else if (type == "ordered_positions") {
      fields_only(answer, {"type"});
      require(file_descriptor(entry) && widget == "structured",
              "Expected a structured positional result list");
    } else if (type == "text") {
      fields_only(answer, {"type", "max_bytes"});
      require(widget == "text" && answer["max_bytes"].is_integer() &&
                  answer["max_bytes"].integer() > 0 && answer["max_bytes"].integer() <= 512,
              "Expected a bounded literal text field");
    } else {
      throw Unsupported("Unsupported question answer type: " + type);
    }
  }
  for (const auto &[id, entry] : result) {
    if (!entry.contains("condition")) continue;
    const auto condition = entry["condition"];
    fields_only(condition, {"parent", "path", "when", "otherwise"});
    auto parent = result.find(required_text(condition, "parent"));
    require(parent != result.end() && !parent->second.contains("condition") &&
                canonical(parent->second["profile"]) == canonical(entry["profile"]),
            "A conditional question requires an unconditional parent in its profile: " + id);
    const auto when = condition["when"];
    fields_only(when, {"path", "equals"});
    require(canonical(when["path"]) == canonical(parent->second["path"]) &&
                canonical(condition["path"]) == canonical(entry["path"]) &&
                !overlaps(entry["path"], parent->second["path"]),
            "Condition and question paths must identify separate parent and child fields");
    check_domain(when["equals"], parent->second["answer"]);
    check_domain(condition["otherwise"], entry["answer"]);
  }
  return result;
}

bool matches_profile(const Json &goal, const Json &descriptor) {
  for (const auto &[key, expected] : descriptor["profile"].members())
    if (canonical(goal[key]) != canonical(expected)) return false;
  return true;
}

bool unoccupied(const Json &goal, const Json &descriptor) {
  const auto path = descriptor["path"];
  if (file_descriptor(descriptor) && v5::file_operation_field(path)) {
    const auto operation = goal[v5::file_operation.key];
    const auto field = path.at(1).text();
    if (field == "kind") return !goal.contains(v5::file_operation.key);
    if (field == "results") return v5::ordered_positions_task(goal) && !operation.contains(field);
    if (v5::adjacent_operation_field(path))
      return v5::adjacent_pair_task(goal) && !operation.contains(field);
    if (operation["kind"].text() != v5::consecutive_run_lengths) return false;
    if ((field == "empty_runs" || field == "after_delimiter_eof" || field == "without_delimiter_eof") &&
        operation["runs"].text() != "delimited") return false;
    if (path.size() == 3 && !operation.contains("predicate")) return true;
  }
  const auto parent = field_parent(goal, path);
  return parent.is_object() && !parent.contains(path.at(path.size() - 1).text());
}

Json answer_value(const Json &answer, const Json &domain) {
  const auto value = answer["value"];
  if (domain["type"].text() == "ordered_positions") {
    require(!answer.contains("unit"), "The positional result list has no separate answer unit");
    v5::validate_position_results(value);
    return value;
  }
  if (domain["type"].text() == "integer") {
    require(value.is_integer() && value.integer() >= domain["minimum"].integer() &&
                required_text(answer, "unit") == domain["unit"].text(),
            "Answer needs an in-domain integer in the displayed unit");
    return value;
  }
  if (domain["type"].text() == "text") {
    require(value.is_string() && !answer.contains("unit") &&
                value.text().size() <= std::size_t(domain["max_bytes"].integer()),
            "Answer needs literal text within the displayed byte limit");
    (void)key(value.text()); // Check UTF-8 without changing the literal.
    return value;
  }
  require(value.is_string() && !answer.contains("unit"), "Answer needs a displayed option value");
  for (const auto &option : domain["options"].items())
    if (option["value"].text() == value.text()) return value;
  throw Unsupported("Answer is outside the displayed options");
}

Json binding_for(const Json &path, const Json &value) {
  auto link = Json::object();
  link.set("path", path);
  link.set("value", value);
  auto links = Json::array();
  links.push(link);
  return links;
}

void record_file_profile(Json draft) {
  auto profile = binding_for(Json::parse(R"(["version"])"), draft["native_goal"]["version"]).at(0);
  profile.set("reason", Json::string(file_profile_selection));
  draft["assumptions"].push(profile);
}

Json mapped_decision(const Json &previous, const Json &descriptor, const Json &value) {
  auto mapped = previous.clone();
  mapped.erase("reason");
  mapped.set("status", Json::string("mapped"));
  mapped.set("bindings", binding_for(descriptor["path"], value));
  auto origin = Json::object();
  origin.set("kind", Json::string("explicit_answer"));
  origin.set("question_id", descriptor["id"]);
  origin.set("descriptor_sha256", Json::string(digest(descriptor)));
  mapped.set("origin", origin);
  if (!descriptor.contains("condition")) mapped.erase("question");
  return mapped;
}

void revise_branch(Json goal, Json decision) {
  const auto condition = decision["condition"], path = condition["path"];
  const auto state = branch_state(goal, condition);
  auto parent = field_parent(goal, path);
  require(parent.is_object(), "Conditional field needs an existing object");
  auto leaf = path.at(path.size() - 1).text();
  auto status = decision["status"].text();
  if (state == Branch::inactive) {
    if (status == "mapped") {
      auto prior = Json::object();
      prior.set("value", decision["bindings"].at(0)["value"]);
      prior.set("origin", decision["origin"]);
      decision.set("previous_answer", prior);
    } else if (status != "inactive") {
      require(!parent.contains(leaf), "Conditional field is already occupied");
    }
    auto fallback = condition["otherwise"];
    parent.set(leaf, fallback);
    decision.set("status", Json::string("inactive"));
    decision.set("bindings", binding_for(path, fallback));
    decision.erase("origin");
    decision.erase("reason");
  } else if (state == Branch::active && status == "inactive") {
    parent.erase(leaf);
    decision.set("status", Json::string("unresolved"));
    decision.set("reason", Json::string("Confirm the now-applicable choice"));
    decision.erase("bindings");
  }
}

Json with_answer(const Json &draft, std::size_t selected, const Json &descriptor,
                 const Json &value) {
  auto updated = draft.clone();
  if (updated.contains("guidance_revision")) {
    const auto revision = updated["guidance_revision"].integer();
    require(revision < std::numeric_limits<std::int64_t>::max(), "Guidance revision exhausted");
    updated.set("guidance_revision", Json::number(revision + 1));
  }
  auto goal = updated["native_goal"];
  const auto path = descriptor["path"];
  if (file_descriptor(descriptor) && v5::file_operation_field(path)) {
    if (!goal.contains(v5::file_operation.key))
      goal.set(v5::file_operation.key, Json::object());
    auto operation = goal[v5::file_operation.key];
    if (path.size() == 3 && !operation.contains("predicate"))
      operation.set("predicate", Json::object());
  }
  auto parent = field_parent(goal, path);
  const auto leaf = path.at(path.size() - 1).text();
  const bool changed = canonical(parent[leaf]) != canonical(value);
  parent.set(leaf, value);
  auto decisions = Json::array();
  const auto prior = updated["decisions"];
  std::set<std::string> sources;
  if (file_descriptor(descriptor) && changed)
    for (const auto &source : updated["goal"]["requirements"].items())
      sources.insert(required_text(source, "id"));
  if (!sources.empty() && goal.contains("admission")) {
    goal.erase("admission");
    auto retained = Json::array();
    for (const auto &fact : updated["assumptions"].items())
      if (fact["path"].at(0).text() != "admission") retained.push(fact);
    updated.set("assumptions", retained);
  }
  for (std::size_t i = 0; i < prior.size(); ++i) {
    auto entry = prior.at(i);
    if (i == selected)
      entry = mapped_decision(entry, descriptor, value);
    else if (entry["condition"]["parent"].text() == descriptor["id"].text())
      revise_branch(goal, entry);
    else if (sources.contains(entry["id"].text()) &&
             (entry["status"].text() == "mapped" || entry["status"].text() == "amended") &&
             std::ranges::any_of(entry["bindings"].items(), [&](const Json &link) {
               return canonical(link["path"]) == canonical(path);
             })) {
      const auto id = entry["id"];
      entry = Json::object();
      entry.set("id", id);
      entry.set("status", Json::string("unresolved"));
      entry.set("reason", Json::string("A reviewed field changed. Confirm source coverage again."));
    }
    decisions.push(entry);
  }
  updated.set("decisions", decisions);
  return updated;
}

bool revisable(const Json &draft, const Json &entry, const Json &descriptor,
               QuestionApplicability &applicability) {
  const auto bindings = entry["bindings"];
  return draft.contains("guidance_revision") &&
         entry["origin"]["descriptor_sha256"].text() == digest(descriptor) &&
         bindings.is_array() && bindings.size() == 1 &&
         canonical(bindings.at(0)["path"]) == canonical(descriptor["path"]) &&
         (!descriptor.contains("condition") ||
          applicability.branch(descriptor) == Branch::active);
}

std::string field_obligation(const std::string &question_id) {
  return "field." + question_id;
}

Json new_file_obligation(Json draft, const Json &descriptor, const std::string &source_id) {
  const auto id = Json::string(field_obligation(required_text(descriptor, "id")));
  auto sources = Json::array();
  sources.push(Json::string(source_id));
  auto derived = Json::object();
  derived.set("id", id);
  derived.set("text", descriptor["prompt"]);
  derived.set("from", sources);
  draft["goal"]["derived"].push(derived);
  auto decision = Json::object();
  decision.set("id", id);
  return decision;
}

Json cited_source(const Json &review, const Json &entry, const Json &descriptor) {
  const auto id = required_text(entry, "id");
  require(id == field_obligation(required_text(descriptor, "id")),
          "File answer must belong to its own field obligation");
  const auto draft = review["draft"];
  for (const auto &derived : draft["goal"]["derived"].items()) {
    if (derived["id"].text() != id) continue;
    const auto from = derived["from"];
    require(from.is_array() && from.size() == 1 &&
                review["citations"]["locations"].contains(from.at(0).text()),
            "File question needs one cited source obligation");
    return from.at(0);
  }
  throw Unsupported("File question needs a separate field obligation");
}
} // namespace

void QuestionApplicability::set_goal(const Json &goal, bool answer_update) {
  ++generation_;
  known_update_ = reuse_ && answer_update && goal_.is_object() && goal.is_object();
  if (known_update_) {
    // Track the registry-declared dependency at its top-level field. Comparing
    // the subtree also catches changes in parent shape and derived writes.
    std::map<std::string, bool> changed;
    std::erase_if(entries_, [&](const auto &item) {
      const auto &field = item.second.field;
      auto [pos, fresh] = changed.try_emplace(field, false);
      if (fresh)
        pos->second = goal_.contains(field) != goal.contains(field) ||
                      canonical(goal_[field]) != canonical(goal[field]);
      return pos->second;
    });
  } else {
    entries_.clear();
    if (reuse_) ++counts_.full_fallbacks;
  }
  goal_ = goal;
}

int QuestionApplicability::evaluate(const Json &descriptor, Check check) {
  std::string field;
  if (reuse_ && goal_.is_object()) {
    if (check == Check::profile) {
      const auto selector = descriptor["profile"];
      if (selector.size() == 1) field = selector.members().front().first;
    } else {
      const auto path = check == Check::target ? descriptor["path"] : descriptor["condition"]["when"]["path"];
      if (path.is_array() && path.size()) field = path.at(0).text();
    }
  }
  const auto key = std::pair{field.empty() ? std::string{} : descriptor["id"].text(), check};
  if (known_update_ && !field.empty()) {
    const auto cached = entries_.find(key);
    if (cached != entries_.end()) {
      ++counts_.reused;
      if (cached->second.generation != generation_) ++counts_.inherited;
      if (check == Check::branch) ++counts_.branches_reused;
      return cached->second.result;
    }
  }
  ++counts_.recomputed;
  int result = 0;
  switch (check) {
  case Check::profile: result = matches_profile(goal_, descriptor); break;
  case Check::target: result = unoccupied(goal_, descriptor); break;
  case Check::branch:
    ++counts_.branches_recomputed;
    result = static_cast<int>(branch_state(goal_, descriptor["condition"]));
    break;
  }
  if (!field.empty()) entries_.insert_or_assign(key, Entry{std::move(field), result, generation_});
  return result;
}

bool QuestionApplicability::profile(const Json &descriptor) {
  return evaluate(descriptor, Check::profile) != 0;
}

bool QuestionApplicability::target_available(const Json &descriptor) {
  return evaluate(descriptor, Check::target) != 0;
}

Branch QuestionApplicability::branch(const Json &descriptor) {
  return static_cast<Branch>(evaluate(descriptor, Check::branch));
}

Json file_goal_options(const Json &registry, const Json &draft, QuestionApplicability *bound) {
  const auto goal = draft["native_goal"];
  QuestionApplicability full;
  if (!bound) full.set_goal(goal);
  auto &applicability = bound ? *bound : full;
  const auto pending = draft["decisions"].items();
  const bool asking = std::ranges::any_of(pending, [](const Json &entry) {
    return entry["status"].text() == "unresolved" && entry.contains("question");
  });
  auto out = Json::object(), fields = Json::array();
  bool known = false;
  for (const auto &[id, descriptor] : descriptors(registry)) {
    if (!file_descriptor(descriptor)) continue;
    known = true;
    if (!asking && applicability.profile(descriptor) && applicability.target_available(descriptor))
      fields.push(descriptor);
  }
  out.set("can_select", Json::boolean(known && goal.is_object() && !goal.size() &&
                                     draft["goal"]["requirements"].size() &&
                                     !draft["goal"]["derived"].size() && !asking));
  out.set("fields", fields);
  return out;
}

Json select_file_goal(const Json &registry, const Json &draft) {
  require(file_goal_options(registry, draft)["can_select"].flag(),
          "A file task requires an open unmapped request");
  auto revised = draft.clone();
  auto goal = Json::object();
  goal.set("version", Json::string(v5::semantic_task_schema));
  for (const auto *key : {"input", "output", "parameters"})
    goal.set(key, Json::object());
  revised.set("native_goal", goal);
  record_file_profile(revised);
  return revised;
}

Json link_file_question(const Json &registry, const Json &draft,
                        const std::string &question_id, const std::string &source_id) {
  const auto review = review_draft(draft);
  require(review["citations"]["locations"].contains(source_id),
          "Choose a cited source obligation");
  for (const auto &descriptor : file_goal_options(registry, draft)["fields"].items()) {
    if (descriptor["id"].text() != question_id) continue;
    for (const auto &source : draft["goal"]["requirements"].items())
      if (source["id"].text() == source_id)
        require(!file_format_source_conflicts(source["quote"].text(), descriptor["path"]),
                "The citation explicitly describes the opposite file direction");
    auto revised = draft.clone();
    auto decision = new_file_obligation(revised, descriptor, source_id);
    decision.set("status", Json::string("unresolved"));
    decision.set("reason", Json::string("File field needs an explicit answer"));
    decision.set("question", descriptor["id"]);
    revised["decisions"].push(decision);
    return revised;
  }
  throw Unsupported("Choose an available file field");
}

namespace {
void collect_file_facts(const Json &value, const Json &prefix, std::map<std::string, Json> &facts) {
  for (const auto &[key, child] : value.members()) {
    if (prefix.size() == 0 && key == "admission") continue;
    auto path = prefix.clone();
    path.push(Json::string(key));
    if (child.is_object())
      collect_file_facts(child, path, facts);
    else if (child.is_string() || (child.is_array() && canonical(path) == R"(["operation","results"])"))
      facts.emplace(canonical(path), binding_for(path, child).at(0));
  }
}

std::map<std::string, Json> file_review_facts(const Json &draft) {
  std::map<std::string, Json> facts;
  collect_file_facts(draft["native_goal"], Json::array(), facts);
  return facts;
}

bool can_reopen_file_sources(const Json &review) {
  // Replacing a grouped import must not discard distinct derived obligations
  // or reset a draft with any unrelated review findings.
  const auto issues = review["blockers"].items();
  return !review["draft"]["goal"]["derived"].size() && !issues.empty() &&
         std::ranges::all_of(issues, [](const Json &issue) {
           return issue["kind"].text() == "source_clause_coverage";
         });
}

bool needs_format_correction(const Json &review, const std::string &id) {
  return std::ranges::any_of(review["blockers"].items(), [&](const Json &issue) {
    return issue["kind"].text() == format_source_direction_issue &&
           issue["source_id"].text() == id && issue["obligation_id"].text() == id;
  });
}
} // namespace

Json reopen_file_sources(const Json &draft) {
  require(can_reopen_file_sources(review_draft(draft)),
          "Choose a grouped file draft to review its clauses separately");
  auto revised = draft_from_request(required_text(draft, "request"));
  auto proposed = draft["native_goal"].clone();
  proposed.erase("admission");
  revised.set("native_goal", proposed);
  record_file_profile(revised);
  return revised;
}

Json file_source_review_options(const Json &review) {
  const auto draft = review["draft"];
  auto out = Json::object(), sources = Json::array(), facts = Json::array();
  out.set("sources", sources);
  out.set("facts", facts);
  if (draft["native_goal"]["version"].text() != v5::semantic_task_schema) return out;
  out.set("can_reopen", Json::boolean(can_reopen_file_sources(review)));
  const auto fields = file_review_facts(draft);
  if (fields.empty() || (fields.size() == 1 && fields.contains(R"(["version"])"))) return out;

  std::set<std::string> unresolved;
  for (const auto &entry : draft["decisions"].items())
    if (entry["status"].text() == "unresolved" && !entry.contains("question"))
      unresolved.insert(required_text(entry, "id"));
  const auto citations = review["citations"]["locations"];
  std::map<std::string, Json> run_conflicts;
  std::map<std::string, Json> required_scopes;
  std::map<std::string, Json> unresolved_clauses;
  for (const auto &issue : review["blockers"].items()) {
    if (issue["kind"].text() == run_eof_issue)
      run_conflicts.emplace(issue["amendment"]["source_id"].text(), issue["amendment"]);
    else if (issue["kind"].text() == "run_eof_scope_required")
      required_scopes.emplace(issue["source_id"].text(), issue["path"]);
    else if (issue["kind"].text() == "run_eof_action_unverified" ||
             issue["kind"].text() == "run_eof_condition_unverified")
      unresolved_clauses.emplace(issue["source_id"].text(), issue["detail"]);
  }
  for (const auto &source : draft["goal"]["requirements"].items()) {
    const auto id = required_text(source, "id");
    if (!citations.contains(id)) continue;
    if (const auto issue = unresolved_clauses.find(id); issue != unresolved_clauses.end()) {
      auto cited = source.clone();
      cited.set("run_clause_unverified", issue->second);
      sources.push(cited);
    } else if (const auto conflict = run_conflicts.find(id); conflict != run_conflicts.end()) {
      auto cited = source.clone();
      cited.set("run_amendment", conflict->second);
      sources.push(cited);
    } else if (const auto scope = required_scopes.find(id); scope != required_scopes.end()) {
      auto cited = source.clone();
      cited.set("required_run_policy_path", scope->second);
      sources.push(cited);
    } else if (needs_format_correction(review, id)) {
      auto correction = source.clone();
      correction.set("correct_format", Json::boolean(true));
      sources.push(correction);
    } else if (unresolved.contains(id)) {
      sources.push(source);
    }
  }
  for (const auto &[path, fact] : fields) facts.push(fact);
  return out;
}

Json file_format_source_links(const Json &review) {
  auto links = Json::object();
  const auto draft = review["draft"];
  if (draft["native_goal"]["version"].text() != v5::semantic_task_schema) return links;

  // An imported direct citation can be reassigned without changing question
  // origins, conditional answers or derived obligations.
  std::map<std::string, Json> direct;
  for (const auto &entry : draft["decisions"].items())
    if (entry["status"].text() == "mapped" && !entry.contains("origin") &&
        !entry.contains("condition"))
      direct.emplace(entry["id"].text(), Json{});
  auto choices = Json::array();
  for (const auto &source : draft["goal"]["requirements"].items()) {
    const auto id = source["id"].text();
    const auto found = direct.find(id);
    if (found == direct.end() || !review["citations"]["locations"].contains(id)) continue;
    found->second = source;
    choices.push(source);
  }

  for (const auto *field : {"input_type", "output_type"}) {
    Json binding;
    std::string origin;
    std::size_t count = 0;
    for (const auto &entry : draft["decisions"].items())
      for (const auto &fact : entry["bindings"].items()) {
        const auto path = fact["path"];
        if (path.size() != 1 || path.at(0).text() != field) continue;
        binding = fact;
        origin = entry["id"].text();
        ++count;
      }
    const auto source = direct.find(origin);
    if (count != 1 || source == direct.end() || source->second.null() ||
        !binding["value"].is_string()) continue;
    auto row = Json::object();
    row.set("binding", binding);
    row.set("source", source->second);
    row.set("choices", choices);
    links.set(field, row);
  }
  return links;
}

Json revise_file_format_sources(const Json &draft, const Json &selections) {
  const auto links = file_format_source_links(review_draft(draft));
  require(selections.is_object() && selections.size() && selections.size() <= 2,
          "Select a cited source for a file format");
  std::map<std::string, std::string> destinations;
  for (const auto &[field, value] : selections.members()) {
    const auto link = links[field];
    const auto id = value.text();
    Json source;
    for (const auto &choice : link["choices"].items())
      if (choice["id"].text() == id) source = choice;
    require(!source.null(), "Choose a cited source for the exact format field");
    if (id == link["source"]["id"].text()) continue;
    require(!file_format_source_conflicts(source["quote"].text(), link["binding"]["path"]),
            "The citation explicitly describes the opposite file direction");
    destinations.emplace(field, id);
  }
  if (destinations.empty()) return draft;

  auto revised = draft.clone(), entries = Json::array();
  for (auto entry : revised["decisions"].items()) {
    const auto id = entry["id"].text();
    auto bindings = Json::array();
    bool changed = false;
    for (const auto &binding : entry["bindings"].items()) {
      const auto path = binding["path"];
      if (path.size() == 1 && destinations.contains(path.at(0).text())) changed = true;
      else bindings.push(binding);
    }
    for (const auto &[field, destination] : destinations)
      if (id == destination) {
        bindings.push(links[field]["binding"]);
        changed = true;
      }
    if (changed && bindings.size()) entry.set("bindings", bindings);
    else if (changed) {
      entry = Json::object();
      entry.set("id", Json::string(id));
      entry.set("status", Json::string("unresolved"));
      entry.set("reason", Json::string("Review this clause after moving its format link"));
    }
    entries.push(entry);
  }
  revised.set("decisions", entries);
  (void)review_draft(revised);
  return revised;
}

namespace {
void record_file_admission(Json draft, const Json &decisions, const std::string &goal_id) {
  auto admission = Json::object(), obligations = Json::array();
  for (const auto &entry : decisions.items()) obligations.push(entry["id"]);
  admission.set("kind", Json::string("confirmed-typed-input"));
  admission.set("goal_id", Json::string(goal_id));
  admission.set("obligation_ids", obligations);
  for (const auto &field : v5::confirmed_input_fields) {
    const auto ids = v5::confirmed_field_obligations(decisions, field);
    if (ids.size()) admission.set(field.obligations, ids);
  }
  const auto write_ids = v5::confirmed_field_obligations(decisions, v5::output_write_failure);
  if (write_ids.size()) admission.set(v5::output_write_failure.obligations, write_ids);
  const auto replacement_ids = v5::confirmed_field_obligations(decisions, v5::output_replacement);
  if (replacement_ids.size()) admission.set(v5::output_replacement.obligations, replacement_ids);
  const auto termination_ids = v5::confirmed_field_obligations(decisions, v5::output_record_termination);
  if (termination_ids.size()) admission.set(v5::output_record_termination.obligations, termination_ids);
  const auto order_ids = v5::confirmed_field_obligations(decisions, v5::output_order);
  if (order_ids.size()) admission.set(v5::output_order.obligations, order_ids);
  const auto package_ids = v5::confirmed_field_obligations(decisions, v5::excluded_build_package);
  if (package_ids.size()) admission.set(v5::excluded_build_package.obligations, package_ids);
  const auto operation_ids = v5::confirmed_field_obligations(decisions, v5::file_operation);
  if (operation_ids.size()) admission.set(v5::file_operation.obligations, operation_ids);
  const auto preprocess_ids = v5::confirmed_field_obligations(decisions, v5::record_preprocess);
  if (preprocess_ids.size()) admission.set(v5::record_preprocess.obligations, preprocess_ids);
  const auto stream_ids = v5::confirmed_field_obligations(decisions, v5::result_record_stream);
  if (stream_ids.size()) admission.set(v5::result_record_stream.obligations, stream_ids);
  draft["native_goal"].set("admission", admission);
  auto assumptions = Json::array();
  for (const auto &fact : draft["assumptions"].items())
    if (fact["path"].at(0).text() != "admission") assumptions.push(fact);
  for (const auto &[key, value] : admission.members()) {
    auto path = Json::parse(R"(["admission"])");
    path.push(Json::string(key));
    auto fact = binding_for(path, value).at(0);
    fact.set("reason", Json::string("Derived from confirmed source review"));
    assumptions.push(fact);
  }
  draft.set("assumptions", assumptions);
}
} // namespace

Json apply_file_grounding(const Json &draft, const Json &reading) {
  auto revised = draft.clone(), goal = reading["goal"].clone();
  revised.set("native_goal", goal);
  auto decisions = Json::array();
  std::map<std::string, std::set<std::string>> cited;
  for (const auto &fact : reading["facts"].items()) {
    const auto path = fact["path"];
    const auto mapped = path.size() > 2 && path.at(0).text() == "operation" &&
                        path.at(1).text() == "results"
                        ? R"(["operation","results"])" : canonical(path);
    for (const auto &source : fact["source_ids"].items())
      cited[source.text()].insert(mapped);
  }
  for (const auto &entry : revised["decisions"].items()) {
    const auto id = required_text(entry, "id");
    const auto unresolved = reading["unresolved"][id];
    auto decision = entry.clone(), bindings = Json::array();
    for (const auto &name : cited[id]) {
      const auto path = Json::parse(name);
      const auto value = field_parent(goal, path)[path.at(path.size() - 1).text()];
      bindings.push(binding_for(path, value).at(0));
    }
    if (!unresolved.null()) {
      decision.set("reason", unresolved);
    } else if (bindings.size()) {
      decision.erase("reason");
      decision.set("status", Json::string("mapped"));
      decision.set("bindings", bindings);
    }
    decisions.push(decision);
  }
  for (const auto &answer : reading["answers"].items()) {
    auto descriptor = answer.clone();
    descriptor.erase("value");
    const auto entry = new_file_obligation(revised, descriptor, required_text(answer, "source_id"));
    const auto path = descriptor["path"];
    const auto value = field_parent(goal, path)[path.at(path.size() - 1).text()];
    auto decision = mapped_decision(entry, descriptor, value);
    for (const auto &related : descriptor["linked_paths"].items()) {
      const auto derived = field_parent(goal, related)[related.at(related.size() - 1).text()];
      decision["bindings"].push(binding_for(related, derived).at(0));
    }
    decisions.push(decision);
  }
  revised.set("decisions", decisions);
  if (!reading["questions"].size() &&
      std::ranges::all_of(decisions.items(), [](const auto &decision) {
        return decision["status"].text() == "mapped";
      }))
    record_file_admission(revised, decisions, "guided." + digest(revised["goal"]));
  return revised;
}

Json confirm_file_source(const Json &draft, const std::string &source_id,
                         const Json &field_paths, const Json &amendment) {
  const auto review = review_draft(draft);
  require(draft["native_goal"]["version"].text() == v5::semantic_task_schema &&
              review["citations"]["locations"].contains(source_id),
          "Confirm a cited file-task source obligation");
  require(field_paths.is_array() && field_paths.size() && field_paths.size() <= 32,
          "Choose file facts that cover this source obligation");
  Json source_clause;
  for (const auto &source : draft["goal"]["requirements"].items())
    if (source["id"].text() == source_id) source_clause = source;
  const auto quote = required_text(source_clause, "quote");
  const auto scoped_path = needs_scoped_run_review(draft, review["citations"]["locations"])
      ? delimiter_scope_path(quote) : nullptr;
  const auto scoped = scoped_path ? scoped_eof_action(quote, scoped_path) : ScopedEofAction{};
  if (scoped_path) {
    const auto issues = review["blockers"].items();
    require(scoped.condition_supported && std::ranges::none_of(issues, [&](const Json &issue) {
              return issue["kind"].text() == "run_eof_condition_unverified" &&
                     issue["source_id"].text() == source_id;
            }),
            "Resolve the full delimiter condition before confirming or amending the EOF action.");
    require(!scoped.policy.empty(),
            "Resolve the requested EOF action for this delimiter condition.");
  }
  const auto conflict = run_eof_conflict(draft["native_goal"], source_clause, scoped_path, scoped.policy);
  const bool amended = !amendment.null();
  require(conflict.null() == !amended,
          conflict.null() ? "There is no current EOF conflict to amend."
                          : "Revise the EOF answer or record an explicit amendment to this clause.");
  const bool correcting = needs_format_correction(review, source_id);
  const auto conflicts = [&](const Json &path) { return file_format_source_conflicts(quote, path); };
  const auto reviewed_fields = file_review_facts(draft);
  auto chosen = Json::array();
  std::set<std::string> seen;
  for (const auto &path : field_paths.items()) {
    const auto name = canonical(path);
    require(seen.insert(name).second && reviewed_fields.contains(name),
            "Choose distinct file facts to confirm");
    require(!conflicts(path), "The citation explicitly describes the opposite file direction");
    if (correcting)
      require(name == R"(["input_type"])" || name == R"(["output_type"])",
              "Choose a corrected format citation");
    chosen.push(reviewed_fields.at(name));
  }
  require(seen.size() > 1 || !seen.contains(R"(["version"])"),
          "A file-task selection needs a reviewed field to cover the source");
  if (scoped_path)
    require(seen.contains(scoped_path),
            "Confirm the separate EOF rule for this delimiter condition.");
  if (amended)
    require(canonical(conflict) == canonical(amendment) && covers_run_amendment(conflict, seen),
            "An amendment needs this exact quoted clause and its selected EOF facts.");
  auto revised = draft.clone();
  if (correcting) {
    for (auto entry : revised["decisions"].items()) {
      if (entry["id"].text() != source_id) continue;
      auto retained = Json::array();
      for (const auto &binding : entry["bindings"].items())
        if (!conflicts(binding["path"]) && !seen.contains(canonical(binding["path"])))
          retained.push(binding);
      for (const auto &binding : chosen.items()) retained.push(binding);
      entry.set("bindings", retained);
      (void)review_draft(revised);
      return revised;
    }
    throw Unsupported("No mapped source obligation was selected");
  }
  auto decisions = Json::array();
  bool confirmed = false, complete = true;
  for (auto entry : revised["decisions"].items()) {
    const auto id = entry["id"];
    if (id.text() == source_id) {
      const auto status = entry["status"].text();
      require(!entry.contains("question") &&
                  (status == "unresolved" || ((amended || scoped_path) && status == "mapped") ||
                   (amended && status == "amended")),
              "Review an unresolved clause, a corrected scope or an explicit EOF amendment.");
      entry = Json::object();
      entry.set("id", id);
      entry.set("status", Json::string(amended ? "amended" : "mapped"));
      entry.set("bindings", chosen);
      if (amended) entry.set("amendment", amendment);
      confirmed = true;
    }
    complete &= entry["status"].text() == "mapped" || entry["status"].text() == "amended";
    decisions.push(entry);
  }
  require(confirmed, "No unresolved source obligation was selected");
  revised.set("decisions", decisions);
  if (complete) record_file_admission(revised, decisions, "guided." + digest(revised["goal"]));
  (void)review_draft(revised);
  return revised;
}

Json imported_file_field_options(const Json &registry, const Json &review) {
  auto options = Json::array();
  const auto draft = review["draft"];
  const auto goal = draft["native_goal"];
  if (goal["version"].text() != v5::semantic_task_schema || review["blockers"].size()) return options;
  std::set<std::string> recorded;
  for (const auto &entry : draft["decisions"].items()) recorded.insert(required_text(entry, "id"));
  std::map<std::string, Json> sources;
  for (const auto &source : draft["goal"]["requirements"].items()) {
    const auto id = required_text(source, "id");
    if (review["citations"]["locations"].contains(id)) sources.emplace(id, source);
  }
  for (const auto &[id, descriptor] : descriptors(registry)) {
    if (!file_descriptor(descriptor) || recorded.contains(field_obligation(id))) continue;
    const auto path = descriptor["path"];
    const auto value = field_parent(goal, path)[path.at(path.size() - 1).text()];
    if (!value.is_string() ||
        !std::ranges::any_of(descriptor["answer"]["options"].items(), [&](const Json &option) {
          return option["value"].text() == value.text();
        })) continue;
    for (const auto &entry : draft["decisions"].items()) {
      const auto source = sources.find(entry["id"].text());
      if (source == sources.end() || entry["status"].text() != "mapped" ||
          !std::ranges::any_of(entry["bindings"].items(), [&](const Json &binding) {
            return canonical(binding["path"]) == canonical(path) &&
                   binding["value"].text() == value.text();
          })) continue;
      auto option = Json::object();
      option.set("descriptor", descriptor);
      option.set("source", source->second);
      option.set("value", value);
      options.push(option);
    }
  }
  return options;
}

Json link_imported_file_field(const Json &registry, const Json &draft,
                              const std::string &question_id, const std::string &source_id) {
  const auto options = imported_file_field_options(registry, review_draft(draft));
  for (const auto &option : options.items()) {
    const auto descriptor = option["descriptor"];
    if (descriptor["id"].text() != question_id || option["source"]["id"].text() != source_id) continue;
    auto revised = draft.clone();
    auto decisions = revised["decisions"];
    // Retain the imported source and its file facts. Generated admission paths
    // are now tracked as assumptions, since the set of obligations expands.
    for (auto entry : decisions.items()) {
      auto facts = Json::array();
      for (const auto &fact : entry["bindings"].items())
        if (fact["path"].at(0).text() != "admission") facts.push(fact);
      entry.set("bindings", facts);
    }
    auto assumptions = Json::array();
    for (const auto &fact : revised["assumptions"].items())
      if (fact["path"].at(0).text() != "admission") assumptions.push(fact);
    revised.set("assumptions", assumptions);
    if (!revised.contains("guidance_revision")) revised.set("guidance_revision", Json::number(0));
    const auto field = new_file_obligation(revised, descriptor, source_id);
    decisions.push(mapped_decision(field, descriptor, option["value"]));
    record_file_admission(revised, decisions, required_text(draft["native_goal"]["admission"], "goal_id"));
    require(!review_draft(revised)["blockers"].size(), "The new source link did not pass draft review");
    return revised;
  }
  throw Unsupported("Choose an imported value and its mapped source");
}

Json revise_file_goal(const Json &registry, const Json &draft, const Json &proposed) {
  auto current = draft["native_goal"].clone();
  require(current["version"].text() == v5::semantic_task_schema,
          "Formal editing requires a versioned file goal");
  current.erase("admission");
  const auto proposed_bytes = canonical(proposed);
  if (proposed_bytes == canonical(current)) return draft;

  v5::validate_semantic_envelope(proposed);
  require(!proposed.contains("admission"), "Review metadata is set by source confirmation");
  (void)v5::semantic_ports_resolved(proposed);
  const auto questions = descriptors(registry);
  std::string selected;
  Json value;
  for (const auto &entry : draft["decisions"].items()) {
    const auto id = entry["origin"]["question_id"].text();
    const auto found = questions.find(id);
    if (entry["status"].text() != "mapped" || found == questions.end() ||
        !file_descriptor(found->second)) continue;
    const auto path = found->second["path"];
    const auto leaf = path.at(path.size() - 1).text();
    const auto candidate_value = field_parent(proposed, path)[leaf];
    auto changed = current.clone();
    field_parent(changed, path).set(leaf, candidate_value);
    if (canonical(changed) != proposed_bytes) continue;
    require(selected.empty(), "The edited field has more than one registered answer");
    selected = id;
    value = candidate_value;
  }
  require(!selected.empty(), "Edit one previously answered file field at a time");
  const auto question = guide_draft(registry, draft, {}, selected);
  require(question["status"].text() == "question", "The edited field is unavailable for revision");
  const auto revised = guide_draft(registry, draft, [&] {
    auto answer = Json::object();
    answer.set("question_sha256", question["question_sha256"]);
    answer.set("action", Json::string("answer"));
    answer.set("value", value);
    return answer;
  }, selected);
  require(revised["status"].text() == "answered", revised["reason"].text("Could not revise the field"));
  return revised["review"]["draft"];
}

Json guide_draft(const Json &registry, const Json &draft, const ReadSubmission &read_answer,
                 std::string_view revise, QuestionApplicability *bound) {
  const auto questions = descriptors(registry);
  const auto review = review_draft(draft);
  const auto goal = draft["native_goal"];
  QuestionApplicability full;
  if (!bound) full.set_goal(goal);
  auto &applicability = bound ? *bound : full;
  auto out = Json::object();
  out.set("schema", Json::string("unllm.goal-guidance/1"));
  out.set("review", review);
  out.set("review_sha256", Json::string(digest(review)));
  auto finish = [&](const std::string &status) {
    out.set("status", Json::string(status));
    return out;
  };
  // Do not let an edit turn an externally inconsistent snapshot into an
  // apparent reconfirmation of an already-stale answer.
  for (const auto &issue : review["blockers"].items()) {
    auto kind = issue["kind"].text();
    if (kind == "inapplicable_answer" || kind == "invalid_inactive_branch" ||
        kind == "conditional_field_already_set")
      return finish("inconsistent_branch");
  }
  const auto decisions = draft["decisions"];
  for (const auto &entry : decisions.items()) {
    if (!entry.contains("condition")) continue;
    auto found = questions.find(entry["question"].text());
    require(found != questions.end() && applicability.profile(found->second) &&
                canonical(found->second["condition"]) == canonical(entry["condition"]),
            "Draft condition disagrees with its registered question");
  }
  std::size_t selected = decisions.size();
  Json descriptor;
  for (std::size_t i = 0; i < decisions.size(); ++i) {
    auto entry = decisions.at(i);
    auto status = entry["status"].text();
    std::string id;
    if (revise.empty()) {
      if (status != "unresolved" || !entry.contains("question")) continue;
      id = entry["question"].text();
    } else {
      if (status != "mapped" || entry["origin"]["question_id"].text() != revise) continue;
      id = std::string(revise);
    }
    auto known = questions.find(id);
    if (known == questions.end() || !applicability.profile(known->second) ||
        canonical(known->second["condition"]) != canonical(entry["condition"])) {
      out.set("reason", Json::string(id));
      return finish("question_inapplicable");
    }
    if (revise.empty()) {
      if (entry.contains("condition") &&
          applicability.branch(known->second) != Branch::active) continue;
      if (!applicability.target_available(known->second)) {
        out.set("reason", Json::string(id));
        return finish("question_inapplicable");
      }
    } else if (!revisable(draft, entry, known->second, applicability)) {
      return finish("revision_inapplicable");
    }
    if (!descriptor.null()) return finish("multiple_questions");
    descriptor = known->second;
    selected = i;
  }
  if (descriptor.null()) {
    if (!revise.empty()) return finish("revision_inapplicable");
    return finish(read_answer ? "unexpected_answer" : "no_question");
  }

  auto question = Json::object();
  question.set("schema", Json::string("unllm.goal-question/1"));
  question.set("descriptor", descriptor);
  question.set("descriptor_sha256", Json::string(digest(descriptor)));
  question.set("obligation_id", decisions.at(selected)["id"]);
  question.set("review_sha256", out["review_sha256"]);
  if (file_descriptor(descriptor))
    question.set("source_obligation_id", cited_source(review, decisions.at(selected), descriptor));
  if (!revise.empty()) question.set("mode", Json::string("revise"));
  if (decisions.at(selected).contains("previous_answer"))
    question.set("previous_answer", decisions.at(selected)["previous_answer"]);
  auto actions = Json::array();
  for (const auto *action : {"answer", "skip", "custom"})
    actions.push(Json::string(action));
  question.set("actions", actions);
  auto pin = digest(question);
  out.set("question", question);
  out.set("question_sha256", Json::string(pin));
  if (!read_answer) return finish("question");
  try {
    const auto answer = read_answer();
    require(required_text(answer, "question_sha256") == pin,
            "Answer belongs to a different question");
    const auto action = required_text(answer, "action");
    if (action == "skip" || action == "custom") {
      fields_only(answer, {"question_sha256", "action"});
      return finish(action == "skip" ? "skipped" : "unresolved_custom");
    }
    require(action == "answer", "Unsupported question action");
    fields_only(answer, {"question_sha256", "action", "value", "unit"});
    const auto value = answer_value(answer, descriptor["answer"]);
    if (file_descriptor(descriptor) && canonical(descriptor["path"]) == v5::excluded_build_package.path)
      require(value.text().size() <= 128 && v5::valid_pkg_config_module(value.text()),
              "Choose one valid pkg-config build package name");
    if (file_descriptor(descriptor) && run_threshold_field(descriptor["path"]))
      v5::validate_run_threshold(value.text());
    const auto revised = review_draft(with_answer(draft, selected, descriptor, value));
    out.set("previous_review_sha256", out["review_sha256"]);
    out.set("answer_sha256", Json::string(digest(answer)));
    out.set("review", revised);
    out.set("review_sha256", Json::string(digest(revised)));
    return finish("answered");
  } catch (const std::exception &error) {
    out.set("reason", Json::string(error.what()));
    return finish("invalid_answer");
  }
}
} // namespace unllm::native::experiment
