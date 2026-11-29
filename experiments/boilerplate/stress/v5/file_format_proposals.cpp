#include "file_format_proposals.h"
#include "file_format_roles.h"

#include "goal_guidance.h"
#include "source_words.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string_view>

namespace unllm::native::experiment {
namespace {
void require(bool ok, const std::string &reason) {
  if (!ok) throw Unsupported(reason);
}

struct Format {
  std::string_view mime;
  std::size_t words = 0;
};

Format format_at(const std::vector<std::string> &tokens, std::size_t i) {
  if (i >= tokens.size()) return {};
  if (tokens[i] == "json") return {"application/json", 1};
  if (tokens[i] != "plain" || i + 1 >= tokens.size()) return {};
  if (tokens[i + 1] == "text") return {"text/plain", 2};
  if (tokens[i + 1] == "-" && i + 2 < tokens.size() && tokens[i + 2] == "text")
    return {"text/plain", 3};
  return {};
}

std::size_t skip_determiner(const std::vector<std::string> &tokens, std::size_t i) {
  return i < tokens.size() && (tokens[i] == "a" || tokens[i] == "an" || tokens[i] == "the" ||
                               tokens[i] == "one" || tokens[i] == "another") ? i + 1 : i;
}

bool json_object_noun(std::string_view word) {
  return word == "array" || word == "object" || word == "document" || word == "file";
}

std::vector<std::string> lower_words(const SourceWords &words) {
  std::vector<std::string> tokens;
  for (const auto &span : words.spans()) {
    auto token = words.text(span);
    for (auto &ch : token) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    tokens.push_back(std::move(token));
  }
  return tokens;
}

void inspect_clause(const Json &source, const Json &location, std::map<std::string, Json> &candidates,
                    std::set<std::string> &ambiguous) {
  const auto quote = source["quote"].text();
  const SourceWords words(quote);
  const auto &spans = words.spans();
  const auto tokens = lower_words(words);
  if (tokens.empty()) return;
  const bool output = tokens[0] == "write";
  const bool have = tokens.size() >= 2 && tokens[0] == "i" && tokens[1] == "have";
  if (!output && !have && tokens[0] != "read") return;
  const std::string field = output ? "output_type" : "input_type";
  std::set<std::string_view> mentions;
  bool opposed = false;
  auto i = skip_determiner(tokens, have ? 2 : 1);
  // A format must describe the direct object, or what that file contains.
  if (i < tokens.size() && (tokens[i] == "second" || tokens[i] == "new")) ++i;
  if (i + 1 < tokens.size() && tokens[i] == "file" &&
      (tokens[i + 1] == "with" || tokens[i + 1] == "containing"))
    i = skip_determiner(tokens, i + 2);
  for (std::size_t j = 0; j < tokens.size(); ++j) {
    const auto &word = tokens[j];
    const auto format = format_at(tokens, j);
    if (!format.mime.empty()) mentions.insert(format.mime);
    opposed |= word == "or" || word == "not" || word == "never" || word == "instead" ||
               word == "?" || word == (output ? "input" : "output") ||
               word == (output ? "source" : "destination");
  }
  if (mentions.empty()) return;
  const auto format = format_at(tokens, i);
  if (mentions.size() != 1 || opposed || format.mime.empty() ||
      (format.mime == "application/json" &&
       (i + format.words >= tokens.size() || !json_object_noun(tokens[i + format.words])))) {
    ambiguous.insert(field);
    return;
  }
  if (candidates.contains(field)) {
    if (candidates.at(field)["value"].text() != format.mime) ambiguous.insert(field);
    return;
  }
  const SourceSpan local{spans[i].begin, spans[i + format.words - 1].end};
  const auto offset = location["begin"].integer();
  auto evidence = Json::object();
  evidence.set("begin", Json::number(offset + local.begin));
  evidence.set("end", Json::number(offset + local.end));
  evidence.set("quote", Json::string(words.text(local)));
  auto proposal = Json::object();
  proposal.set("source_id", source["id"]);
  proposal.set("source_quote", source["quote"]);
  proposal.set("evidence", evidence);
  proposal.set("value", Json::string(std::string(format.mime)));
  candidates.emplace(field, proposal);
}
bool lexical_format_source_conflicts(const std::string &quote, const std::string &field) {
  const auto tokens = lower_words(SourceWords(quote));
  const auto word = [&](std::size_t i) -> std::string_view {
    return i < tokens.size() ? std::string_view(tokens[i]) : std::string_view{};
  };
  const auto subject = skip_determiner(tokens, 0);
  std::string_view role;
  std::size_t first = 0;
  if (word(0) == "read" || word(0) == "write") {
    role = word(0) == "read" ? "input" : "output";
    first = 1;
  } else if ((word(subject) == "input" || word(subject) == "output") &&
             word(subject + 1) == "file" &&
             (word(subject + 2) == "holds" || word(subject + 2) == "contains" ||
              word(subject + 2) == "uses" || word(subject + 2) == "is")) {
    role = word(subject);
    first = subject + 3;
  } else {
    return false;
  }
  const bool input = role == "input";
  const auto opposite = input ? "output" : "input";
  if (field != (input ? "output_type" : "input_type")) return false;
  auto at = skip_determiner(tokens, first);
  if (word(at) == "second" || word(at) == "new") ++at;
  if (word(at) == "file" && (word(at + 1) == "with" || word(at + 1) == "containing"))
    at = skip_determiner(tokens, at + 2);
  const auto format = format_at(tokens, at);
  if (format.mime.empty() ||
      (format.mime == "application/json" && !json_object_noun(word(at + format.words))))
    return false;

  // Require a single, affirmative direction. An unrecognized or mixed
  // quotation remains available for the reviewer to interpret.
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    const auto token = word(i);
    if (token == "not" || token == "never" || token == "no" || token == "or" ||
        token == "instead" || token == "unless" || token == "if" || token == "without" ||
        token == "?" || token == ";" || (token == "." && i + 1 < tokens.size()) ||
        (i > at && !format_at(tokens, i).mime.empty()) ||
        (token == opposite && (word(i + 1) == "file" || word(i + 1) == "format" ||
                               word(i + 1) == "is" || (i > 0 && word(i - 1) == "and"))))
      return false;
    if (input ? (token == "write" || token == "return" || token == "save" || token == "into" ||
                 token == "emit")
              : (token == "read" || token == "load" || token == "parse" || token == "from"))
      return false;
  }
  return true;
}
} // namespace

bool file_format_source_conflicts(const std::string &quote, const Json &path) {
  if (path.size() != 1 || !path.is_array()) return false;
  const auto field = path.at(0).text();
  if (field != "input_type" && field != "output_type") return false;
  return lexical_format_source_conflicts(quote, field) ||
         ace_file_format_source_conflicts(quote, field);
}

Json file_format_proposals(const Json &registry, const Json &draft) {
  const auto fields = file_goal_options(registry, draft)["fields"];
  auto result = Json::array();
  if (!fields.size()) return result;
  const auto review = review_draft(draft);
  const auto citations = review["citations"];
  if (citations["status"].text() != "located") return result;
  std::map<std::string, Json> candidates;
  std::set<std::string> ambiguous;
  for (const auto &source : draft["goal"]["requirements"].items())
    inspect_clause(source, citations["locations"][source["id"].text()], candidates, ambiguous);
  for (const auto &descriptor : fields.items()) {
    const auto path = descriptor["path"];
    if (path.size() != 1) continue;
    const auto field = path.at(0).text();
    if (ambiguous.contains(field) || !candidates.contains(field)) continue;
    auto proposal = candidates.at(field);
    const auto options = descriptor["answer"]["options"];
    if (!std::ranges::any_of(options.items(), [&](const Json &option) {
          return option["value"].text() == proposal["value"].text();
        }))
      continue;
    proposal.set("question_id", descriptor["id"]);
    proposal.set("path", path);
    proposal.set("prompt", descriptor["prompt"]);
    proposal.set("options", options);
    result.push(proposal);
  }
  return result;
}

Json review_file_formats(const Json &registry, const Json &draft, const Json &selections) {
  const auto proposals = file_format_proposals(registry, draft);
  require(proposals.size() && selections.is_array() && selections.size() == proposals.size(),
          "Review each current format proposal");
  std::map<std::string, Json> selected;
  for (const auto &selection : selections.items()) {
    fields_only(selection, {"question_id", "value"});
    const auto id = required_text(selection, "question_id");
    require(selection.contains("value") &&
                (selection["value"].null() || selection["value"].is_string()) &&
                selected.emplace(id, selection["value"]).second,
            "Select a format value or leave the field open");
  }
  auto revised = draft;
  for (const auto &proposal : proposals.items()) {
    const auto id = proposal["question_id"].text();
    require(selected.contains(id), "Selection does not match a current format proposal");
    const auto value = selected.at(id);
    if (value.null()) continue;
    const auto linked = link_file_question(registry, revised, id, proposal["source_id"].text());
    const auto question = guide_draft(registry, linked);
    auto answer = Json::object();
    answer.set("question_sha256", question["question_sha256"]);
    answer.set("action", Json::string("answer"));
    answer.set("value", value);
    const auto result = guide_draft(registry, linked, [&] { return answer; });
    require(result["status"].text() == "answered", "Refused format selection: " + result["reason"].text());
    revised = result["review"]["draft"];
  }
  return revised;
}
} // namespace unllm::native::experiment
