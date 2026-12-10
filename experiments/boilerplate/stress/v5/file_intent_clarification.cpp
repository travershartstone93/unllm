#include "file_intent_clarification.h"

#include "file_format_proposals.h"
#include "file_request_grounding.h"
#include "goal_citation_validation.h"
#include "goal_guidance.h"

namespace unllm::native::experiment {
namespace {
constexpr std::size_t submission_limit = 96;
constexpr std::size_t submission_byte_limit = 65536;

void require(bool ok, const std::string &message) {
  if (!ok) throw Unsupported(message);
}

struct Turn {
  Json review, ticket;
};

Turn next_turn(const Json &registry, const Json &draft, const std::string &request_pin,
               const std::string &registry_pin, std::size_t index, bool propose_formats,
               const Json &file_reading) {
  const auto guidance = guide_draft(registry, draft);
  const auto review = guidance["review"];
  auto ticket = Json::object();
  ticket.set("schema", Json::string("unllm.file-clarification-ticket/1"));
  ticket.set("request_sha256", Json::string(request_pin));
  ticket.set("registry_sha256", Json::string(registry_pin));
  ticket.set("review_sha256", guidance["review_sha256"]);
  ticket.set("turn", Json::number(index));
  if (!file_reading.null()) {
    const auto pending = file_reading["questions"];
    ticket.set("cited_clauses", draft["goal"]["requirements"]);
    ticket.set("grounded_fields", file_reading["facts"]);
    if (file_reading.contains("file_roles"))
      ticket.set("file_roles", file_reading["file_roles"]);
    if (pending.size()) {
      ticket.set("kind", Json::string("question"));
      ticket.set("question", pending.at(0));
    } else {
      ticket.set("kind", Json::string("review"));
    }
    ticket.set("approve_available", Json::boolean(!pending.size() && !review["blockers"].size()));
    return {review, ticket};
  }
  if (guidance["status"].text() == "question") {
    ticket.set("kind", Json::string("question"));
    ticket.set("question", guidance["question"]);
    ticket.set("question_sha256", guidance["question_sha256"]);
  } else {
    require(guidance["status"].text() == "no_question", "Unexpected pending file question");
    const auto fields = file_goal_options(registry, draft)["fields"];
    ticket.set("kind", Json::string("review"));
    ticket.set("fields", fields);
    ticket.set("cited_clauses", draft["goal"]["requirements"]);
    ticket.set("source_review", file_source_review_options(review));
    ticket.set("approve_available", Json::boolean(!review["blockers"].size()));
    if (propose_formats) ticket.set("format_proposals", file_format_proposals(registry, draft));
    // The file profile needs an input type. Let the user choose its source
    // from the original request before asking the registered question.
    for (const auto &field : fields.items())
      if (canonical(field["path"]) == R"(["input_type"])") {
        ticket.set("suggested_question", field);
        break;
      }
  }
  return {review, ticket};
}

Json answer_question(const Json &registry, const Json &draft, const Json &ticket,
                     const Json &submission, const std::string &action) {
  fields_only(submission, {"ticket_sha256", "action", "value"});
  require(action == "answer" || (action == "skip" && !submission.contains("value")),
          "Answer or skip the open question");
  auto answer = Json::object();
  answer.set("action", submission["action"]);
  answer.set("question_sha256", ticket["question_sha256"]);
  if (submission.contains("value")) answer.set("value", submission["value"]);
  const auto guidance = guide_draft(registry, draft, [&answer] { return answer; });
  if (guidance["status"].text() == "skipped") return draft;
  require(guidance["status"].text() == "answered",
          "Question refused: " + guidance["status"].text() + " " + guidance["reason"].text());
  return guidance["review"]["draft"];
}
} // namespace

Json clarify_file_request(const std::filesystem::path &registry_path,
                          const std::filesystem::path &request_path,
                          const std::filesystem::path &submissions_path, bool propose_formats) {
  const auto request = read_file(request_path, goal_request_byte_limit);
  const auto registry_bytes = read_file(registry_path, question_registry_file_limit);
  const auto registry = Json::parse(registry_bytes);
  const auto request_pin = sha256(request), registry_pin = sha256(registry_bytes);
  auto initial = select_file_goal(registry, draft_from_request(request));
  auto clauses = initial["goal"]["requirements"];
  auto file_answers = Json::object();
  auto file_reading = read_file_request(clauses);
  auto draft = file_reading.null() ? initial : apply_file_grounding(initial, file_reading);
  const auto submissions = submissions_path.empty() ? Json::array()
      : Json::parse(read_file(submissions_path, submission_byte_limit));
  require(submissions.is_array() && submissions.size() <= submission_limit,
          "Expected a bounded array of clarification submissions");

  Json decision;
  bool supplied_details = false;
  std::size_t index = 0;
  for (const auto &submission : submissions.items()) {
    require(decision.null(), "Clarification is already closed");
    const auto turn = next_turn(registry, draft, request_pin, registry_pin, index++,
                                propose_formats, file_reading);
    const auto ticket = turn.ticket;
    require(required_text(submission, "ticket_sha256") == digest(ticket),
            "Submission belongs to a different clarification turn");
    const auto action = required_text(submission, "action");
    if (!file_reading.null() && action != "approve") {
      require(ticket["kind"].text() == "question",
              "Review the cited file requirements. Change the request to change a stated rule.");
      fields_only(submission, {"ticket_sha256", "action", "value"});
      require(action == "answer" || (action == "skip" && !submission.contains("value")),
              "Answer or skip the missing file requirement");
      if (action == "answer") {
        require(submission.contains("value"), "Choose a displayed answer");
        if (ticket["question"]["answer_kind"].text() == "source_text") {
          const auto details = submission["value"].text();
          require(!supplied_details && submission["value"].is_string() && !details.empty(),
                  "Submit the missing requirements as a single source passage");
          initial = select_file_goal(registry, draft_from_request(request + "\n\n" + details));
          clauses = initial["goal"]["requirements"];
          supplied_details = true;
          file_reading = read_file_request(clauses);
          require(!file_reading.null(), "The additional text did not resolve the file task");
          draft = apply_file_grounding(initial, file_reading);
          continue;
        }
        file_answers.set(required_text(ticket["question"], "id"), submission["value"]);
        file_reading = read_file_request(clauses, file_answers);
        draft = apply_file_grounding(initial, file_reading);
      }
      continue;
    }
    if (ticket["kind"].text() == "question") {
      draft = answer_question(registry, draft, ticket, submission, action);
    } else if (action == "review_formats" && propose_formats) {
      fields_only(submission, {"ticket_sha256", "action", "selections"});
      draft = review_file_formats(registry, draft, submission["selections"]);
    } else if (action == "choose_field") {
      fields_only(submission, {"ticket_sha256", "action", "question_id", "source_id"});
      draft = link_file_question(registry, draft, required_text(submission, "question_id"),
                                 required_text(submission, "source_id"));
    } else if (action == "confirm_source") {
      fields_only(submission, {"ticket_sha256", "action", "source_id", "paths"});
      draft = confirm_file_source(draft, required_text(submission, "source_id"), submission["paths"]);
    } else if (action == "approve") {
      fields_only(submission, {"ticket_sha256", "action", "approve"});
      require(ticket["approve_available"].flag() && submission["approve"].is_boolean(),
              "Review the remaining obligations before approving");
      auto approval = Json::object();
      approval.set("review_sha256", ticket["review_sha256"]);
      approval.set("approve", submission["approve"]);
      decision = decide_draft(draft, [&approval] { return approval; });
      require(decision["status"].text() == "approved" || decision["status"].text() == "declined",
              "Shared draft approval refused the file goal");
    } else {
      throw Unsupported("Choose a cited field, confirm a cited clause, or approve the reviewed draft");
    }
  }

  auto out = Json::object();
  out.set("schema", Json::string("unllm.file-clarification/1"));
  out.set("request_sha256", Json::string(request_pin));
  out.set("registry_sha256", Json::string(registry_pin));
  out.set("accepted_submissions", Json::number(index));
  if (decision.null()) {
    const auto turn = next_turn(registry, draft, request_pin, registry_pin, index,
                                propose_formats, file_reading);
    out.set("status", Json::string("clarify"));
    out.set("review", turn.review);
    out.set("ticket", turn.ticket);
    out.set("ticket_sha256", Json::string(digest(turn.ticket)));
  } else {
    out.set("status", decision["status"]);
    out.set("decision", decision);
  }
  return out;
}
} // namespace unllm::native::experiment
