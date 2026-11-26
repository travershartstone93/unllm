#include "goal_guidance.h"

#include <map>
#include <set>

namespace unllm::native::experiment {
namespace {
void require(bool condition, const std::string &message) {
  if (!condition) throw Unsupported(message);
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
                        "widget", "required", "answer"});
    const auto id = required_text(entry, "id");
    require(result.emplace(id, entry).second, "Duplicate question: " + id);
    require(entry["version"].is_integer() && entry["version"].integer() == 1 &&
                entry["required"].is_boolean() && entry["required"].flag(),
            "Unsupported question version or requiredness: " + id);
    required_text(entry, "prompt");
    required_text(entry, "help");
    const auto profile = entry["profile"];
    fields_only(profile, {"schema", "program"});
    require(profile.size() == 1, "Expected one native profile selector");
    required_text(profile, profile.contains("schema") ? "schema" : "program");
    const auto path = entry["path"];
    require(path.is_array() && path.size() && path.size() <= 8,
            "Question needs a bounded field path");
    for (const auto &key : path.items())
      require(key.is_string() && !key.text().empty() &&
                  key.text().find('\0') == std::string::npos,
              "Invalid question field path");
    auto top = path.at(0).text();
    require(top != "schema" && top != "program", "A question cannot change the native profile");

    const auto widget = required_text(entry, "widget");
    const auto answer = entry["answer"];
    auto type = required_text(answer, "type");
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
    } else {
      throw Unsupported("Unsupported question answer type: " + type);
    }
  }
  return result;
}

Json field_parent(Json goal, const Json &path) {
  for (std::size_t i = 0; i + 1 < path.size(); ++i)
    goal = goal[path.at(i).text()];
  return goal;
}

bool applicable(const Json &goal, const Json &descriptor) {
  for (const auto &[key, expected] : descriptor["profile"].members())
    if (canonical(goal[key]) != canonical(expected)) return false;
  const auto path = descriptor["path"];
  const auto parent = field_parent(goal, path);
  return parent.is_object() && !parent.contains(path.at(path.size() - 1).text());
}

Json answer_value(const Json &answer, const Json &domain) {
  const auto value = answer["value"];
  if (domain["type"].text() == "integer") {
    require(value.is_integer() && value.integer() >= domain["minimum"].integer() &&
                required_text(answer, "unit") == domain["unit"].text(),
            "Answer needs an in-domain integer in the displayed unit");
    return value;
  }
  require(value.is_string() && !answer.contains("unit"), "Answer needs a displayed option value");
  for (const auto &option : domain["options"].items())
    if (option["value"].text() == value.text()) return value;
  throw Unsupported("Answer is outside the displayed options");
}

Json with_answer(const Json &draft, std::size_t selected, const Json &descriptor,
                 const Json &value) {
  auto updated = draft.clone();
  const auto path = descriptor["path"];
  field_parent(updated["native_goal"], path).set(path.at(path.size() - 1).text(), value);
  auto link = Json::object();
  link.set("path", path);
  link.set("value", value);
  auto links = Json::array();
  links.push(link);
  auto origin = Json::object();
  origin.set("kind", Json::string("explicit_answer"));
  origin.set("question_id", descriptor["id"]);
  origin.set("descriptor_sha256", Json::string(digest(descriptor)));
  auto decisions = Json::array();
  const auto prior = updated["decisions"];
  for (std::size_t i = 0; i < prior.size(); ++i) {
    if (i != selected) {
      decisions.push(prior.at(i));
      continue;
    }
    auto mapped = Json::object();
    mapped.set("id", prior.at(i)["id"]);
    mapped.set("status", Json::string("mapped"));
    mapped.set("bindings", links);
    mapped.set("origin", origin);
    decisions.push(mapped);
  }
  updated.set("decisions", decisions);
  return updated;
}
} // namespace

Json guide_draft(const Json &registry, const Json &draft, const char *answer_path) {
  const auto questions = descriptors(registry);
  const auto review = review_draft(draft);
  auto out = Json::object();
  out.set("schema", Json::string("unllm.goal-guidance/1"));
  out.set("review", review);
  out.set("review_sha256", Json::string(digest(review)));
  auto finish = [&](const std::string &status) {
    out.set("status", Json::string(status));
    return out;
  };
  const auto decisions = draft["decisions"];
  std::size_t selected = decisions.size();
  Json descriptor;
  for (std::size_t i = 0; i < decisions.size(); ++i) {
    auto entry = decisions.at(i);
    if (entry["status"].text() != "unresolved" || !entry.contains("question")) continue;
    const auto id = entry["question"].text();
    auto known = questions.find(id);
    if (known == questions.end() || !applicable(draft["native_goal"], known->second)) {
      out.set("reason", Json::string(id));
      return finish("question_inapplicable");
    }
    if (!descriptor.null()) return finish("multiple_questions");
    descriptor = known->second;
    selected = i;
  }
  if (descriptor.null()) return finish(answer_path ? "unexpected_answer" : "no_question");

  auto question = Json::object();
  question.set("schema", Json::string("unllm.goal-question/1"));
  question.set("descriptor", descriptor);
  question.set("descriptor_sha256", Json::string(digest(descriptor)));
  question.set("obligation_id", decisions.at(selected)["id"]);
  question.set("review_sha256", out["review_sha256"]);
  auto actions = Json::array();
  for (const auto *action : {"answer", "skip", "custom"})
    actions.push(Json::string(action));
  question.set("actions", actions);
  auto pin = digest(question);
  out.set("question", question);
  out.set("question_sha256", Json::string(pin));
  if (!answer_path) return finish("question");
  try {
    const auto answer = Json::parse(read_file(answer_path, 4096));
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
