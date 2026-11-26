#include "paragraph_intake.h"
#include "algorithm_goal.h"
#include "unllm/symbolic/grounding.h"
#include "unllm/symbolic/sentences.h"

#include <unicode/uchar.h>
#include <unicode/utf8.h>

namespace unllm::native {
namespace {
struct Span {
  std::size_t start, end;
};

std::vector<Span> content_spans(const std::string &source) {
  std::vector<Span> spans;
  std::size_t start = 0;
  for (const auto end : sentence_ends(source)) {
    Span trimmed{end, end};
    int32_t cursor = static_cast<int32_t>(start);
    while (cursor < static_cast<int32_t>(end)) {
      const auto offset = static_cast<std::size_t>(cursor);
      UChar32 ch;
      U8_NEXT(source.data(), cursor, static_cast<int32_t>(end), ch);
      if (ch <= 0)
        throw Unsupported("Invalid UTF-8 or NUL in programming request");
      if (!u_isUWhiteSpace(ch)) {
        if (trimmed.start == end)
          trimmed.start = offset;
        trimmed.end = static_cast<std::size_t>(cursor);
      }
    }
    if (trimmed.start < trimmed.end)
      spans.push_back(trimmed);
    start = end;
  }
  return spans;
}

Json inspect_sentence(const std::string &source, Span span,
                      const std::filesystem::path &resources,
                      SemanticParser &parser, Deadline deadline) {
  const auto text = source.substr(span.start, span.end - span.start);
  auto row = Json::object();
  row.set("byte_start", Json::number(span.start));
  row.set("byte_end", Json::number(span.end));
  row.set("text", Json::string(text));
  ParseStats stats;
  std::string stage = "sentence_input";
  auto unresolved = [&](const char *status, const std::exception &error) {
    if (stage == "semantic_analysis" && !stats.readings && stats.attempts)
      stage = "grammar";
    row.set("status", Json::string(status));
    row.set("diagnostic", Json::string(error.what()));
  };
  try {
    if (text.size() > AceClient::sentence_byte_limit ||
        text.find_first_of("\r\n") != std::string::npos)
      throw Unsupported("Sentence exceeds the ACE input limits");
    if (std::chrono::steady_clock::now() >= deadline)
      throw ResourceLimit(
          "Programming request deadline reached before sentence");
    stage = "semantic_analysis";
    const auto meaning = parser.parse(
        text,
        [](const std::string &, bool) -> std::string {
          throw Unsupported("Unbound factual entity in programming request");
        },
        {}, deadline, true, &stats);
    stage = "requirement_grounding";
    const auto goals = interval_candidates(meaning, text);
    if (goals.size() > 1)
      throw Ambiguous("Specify which interval or operation you intend.");
    const auto local =
        goals.size() ? goals.at(0)["goal"] : ground_program(meaning, resources);
    row.set("status", Json::string("locally_grounded"));
    row.set("local_contract_sha256", Json::string(digest(local)));
  } catch (const Unsupported &error) {
    unresolved("unsupported", error);
  } catch (const Ambiguous &error) {
    unresolved("ambiguous", error);
  } catch (const ResourceLimit &error) {
    if (stage == "semantic_analysis" && stats.attempts)
      stage = "grammar";
    unresolved("resource_limit", error);
  }
  row.set("stage", Json::string(stage));
  row.set("ace_attempts", Json::number(stats.attempts));
  row.set("grammar_readings", Json::number(stats.readings));
  return row;
}
} // namespace

Json inspect_program_paragraphs(const std::string &source,
                                const std::filesystem::path &resources,
                                SemanticParser &parser, Deadline deadline) {
  const auto spans = content_spans(source);
  if (spans.empty())
    throw Unsupported("Programming request has no sentence content");
  auto sentences = Json::array();
  std::size_t first_unresolved = 0;
  bool limited = false;
  for (const auto span : spans) {
    auto row = inspect_sentence(source, span, resources, parser, deadline);
    const auto status = row["status"].text();
    if (!first_unresolved && status != "locally_grounded")
      first_unresolved = sentences.size() + 1;
    limited |= status == "resource_limit";
    sentences.push(row);
  }
  auto intake = Json::object();
  intake.set("request_sha256", Json::string(sha256(source)));
  intake.set("request_bytes", Json::number(source.size()));
  intake.set("sentences", sentences);
  auto report = Json::object();
  report.set("status",
             Json::string(limited ? "resource_limit" : "unsupported"));
  if (first_unresolved) {
    const auto row = sentences.at(first_unresolved - 1);
    intake.set("first_unresolved_sentence", Json::number(first_unresolved));
    report.set("text",
               Json::string("Sentence " + std::to_string(first_unresolved) +
                            " could not be bound "
                            "to a program requirement. " +
                            row["diagnostic"].text()));
  } else {
    report.set(
        "text",
        Json::string(
            "The sentences have separate interpretations. A complete program "
            "requires linking their requirements across sentences."));
  }
  report.set("program_intake", intake);
  return report;
}
} // namespace unllm::native
