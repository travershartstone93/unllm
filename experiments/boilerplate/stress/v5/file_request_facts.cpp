#include "file_request_facts.h"

#include "semantic_task.h"
#include <algorithm>
#include <array>
#include <regex>
#include <string_view>

namespace unllm::native::experiment {
void record_file_fact(FileFact &fact, const Json &value, const std::string &source,
                      FileIssues &issues) {
  if (!fact.value.null() && canonical(fact.value) != canonical(value)) {
    issues[source] = "This clause conflicts with another stated requirement.";
    return;
  }
  fact.value = value;
  if (std::ranges::find(fact.sources, source) == fact.sources.end()) fact.sources.push_back(source);
}

namespace {
const std::string line = R"((?:lines?|records?|rows?|labels?|codes?|scans?|entries|entry|items?|identifiers?|ids?|tokens?|names?))";
const std::string declared_line = R"((?:[a-z]+[- ]){0,2})" + line;
const std::string count = R"((one|two|three|four|five|six|seven|eight|[1-8]))";
const std::string positions = R"((?:line numbers?|record positions?|positions?|indices|indexes|integers?))";
const std::string file = R"((?:input(?: (?:file|text))?|file|manifest|log|sequence|list|[a-z]+ log))";

class Clause {
  std::string_view rest_;
  std::match_results<std::string_view::const_iterator> pieces_;

public:
  explicit Clause(std::string_view text) : rest_(text) {}

  bool take(const std::regex &pattern) {
    if (!std::regex_search(rest_.begin(), rest_.end(), pieces_, pattern,
                           std::regex_constants::match_continuous)) return false;
    const auto length = static_cast<std::size_t>(pieces_.length());
    if (length < rest_.size() && rest_[length] != ' ' && rest_[length] != ',' &&
        rest_[length] != ';') return false;
    rest_.remove_prefix(length);
    if (const auto next = rest_.find_first_not_of(' '); next != rest_.npos)
      rest_.remove_prefix(next);
    else
      rest_ = {};
    return true;
  }

  std::string group(std::size_t index) const { return pieces_[index].str(); }
  bool empty() const { return rest_.empty(); }
  std::string remainder() const { return std::string(rest_); }
};

std::size_t integer_word(std::string_view word) {
  constexpr std::array words{"zero", "one", "two", "three", "four", "five", "six", "seven", "eight"};
  if (word.size() == 1 && word.front() >= '0' && word.front() <= '8') return word.front() - '0';
  return std::ranges::find(words, word) - words.begin();
}

struct Syntax {
  const std::regex each{R"((?:for each|for every) )" + line};
  const std::regex file_ref{R"(in (?:the )?(?:supplied |given |input )?(ascii )?(?:text )?(?:file|input))"};
  const std::regex measurement{R"((?:report|write|return|output|give|measure) (?:its|the) (?:(byte|character|unicode code-point|unicode code point) )?(?:length|size))"};
  const std::regex record_unit{R"(in (bytes|characters|unicode code points))"};
  const std::regex declare_unit{R"((?:use|measure (?:each )?length in) (bytes|characters|unicode code points)(?: as the unit)?)"};
  const std::regex order{R"((?:,? )?(?:in (?:the )?(?:original|input|file|source) order|in the order (?:scanned|read|recorded|received|given|provided)))"};
  const std::regex declare_order{R"((?:keep|preserve|use) (?:the )?(?:original|input|file|source) (?:record )?order)"};
  const std::regex output_format{R"(as (?:a |one )?json array)"};
  const std::regex array_items{R"(of (nonnegative )?integers)"};
  const std::regex comma{R"(,)"};
  const std::regex join{R"((?:(?:, )?and|;))"};
  const std::regex input_paths{R"(input and output are distinct paths)"};
  const std::regex format_space{R"(json whitespace is immaterial)"};
  const std::regex input_file{R"((?:the )?input is (?:an? |the )(?:existing )?(ascii )?(?:plain )?(?:text )?file)"};
  const std::regex read{R"((?:read|load) (?:the |an? )?(?:[a-z]+ ){0,3}(?:file|manifest|log|list)?(?: of )?)" + line + R"((?= in ))"};
  const std::regex input_log{R"((?:its |the )?input is (?:an? |the )(?:[a-z]+ ){0,3}(?:log|file|list|manifest))"};
  const std::regex header{R"((?:build|make|create) (?:a|an) (?:file tool|file-to-file (?:tool|program))(?: for (?:the )?(?:[a-z]+ ){0,2}[a-z]+)?)"};
  const std::regex one_per_line{R"((?:there is |with )?one )" + declared_line + R"( per line)"};
  const std::regex lf{R"((?:with lf line endings|(?:, )?separated by lf|(?:the )?(?:lines|records|rows) are separated by lf))"};
  const std::regex other_separator{R"(with (crlf|cr) line endings)"};
  const std::regex input_domain{R"((?:each |the )?)" + declared_line + R"( (?:contains?|consists? of|(?:is|are) made of) (?:only )?ascii (?:letters and digits|letters or digits|alphanumeric characters)(?:,? and (?:letter )?case matters)?)"};
  const std::regex read_only{R"((?:leave|keep) (?:the )?input(?: file| [a-z]+)? (?:untouched|unchanged|intact))"};
  const std::regex replace{R"((?:replace|overwrite) (?:any |the )?(?:previous|existing) output(?: file)?|(?:create or replace|replace or create) (?:the )?output(?: file)?)"};
  const std::regex as_format{R"((?:with|as) (?:a |one )?json array)"};
  const std::regex success{R"((?:and )?exit (?:with (?:status|code) )?0)"};
  const std::regex output_action{R"((?:write|save|return|report) (?:the )?)" + count + " " + positions};
  const std::regex output_subject{R"((?:write|save|return|report) (?:the )?(?:answer|result))"};
  const std::regex output_count{R"(containing (?:that |the )?)" + count + " " + positions};
  const std::regex destination{R"(to (?:the )?(?:requested )?output(?: file)?)"};
  const std::regex optional_tail{R"((?:the )?(?:last|final) )" + declared_line + R"( may end with or without lf)"};
  const std::regex tail_entity{R"((?:a |the )?(?:final|last) nonempty unterminated )" + line};
  const std::regex tail_action{R"((?:counts as|is) one (?:line|record))"};
  const std::regex blank{R"((?:lines|records) (?:can|may) be (?:blank|empty)|(?:keep|include) (?:blank|empty) (?:lines|records))"};
  const std::regex drop_blank{R"((?:skip|discard|ignore|drop) (?:blank|empty) (?:lines|records))"};
  const std::regex trailing_entity{R"((?:a |the )?(?:trailing|final) lf)"};
  const std::regex trailing_end{R"((?:terminates|ends) (?:the )?(?:current|last) (?:line|record))"};
  const std::regex no_extra{R"((?:and )?(?:does not add another|does not create an extra (?:line|record)))"};
  const std::regex empty_entity{R"((?:a |an |the )?(?:zero-byte|empty) )" + file};
  const std::regex empty_count{R"((?:contains|has) (?:zero|0|no) )" + line};
};
} // namespace

bool FileRequestFacts::read(const std::string &text, const std::string &source, FileIssues &issues) {
  static const Syntax s;
  Clause words(text);

  const auto fact = [&](const char *path, const char *value) {
    record_file_fact(fields[path], Json::string(value), source, issues);
  };
  const auto input = [&] {
    fact(R"(["input_type"])", "text/plain");
    fact(R"(["input","port"])", "strings");
    fact(R"(["input","cardinality"])", "sequence");
  };
  const auto ordered_records = [&] {
    fact(R"(["input","role"])", "ordered_text_records");
  };
  const auto lf = [&] {
    ordered_records();
    fact(R"(["input","record_framing"])", v5::lf_delimited_bytes);
    fact(R"(["input","separator_policy"])", v5::exclude_record_separator);
  };
  const auto output = [&] {
    fact(R"(["output_type"])", "application/json");
    fact(R"(["output","port"])", "integers");
    output_sources.push_back(source);
  };
  const auto access = [&] { fact(R"(["input","access"])", "read_only"); };
  const auto trailing = [&] { fact(R"(["input","trailing_separator"])", "terminates_record"); };
  const auto tail = [&] { fact(R"(["input","unterminated_record"])", "include_nonempty"); };
  const auto read_unit = [&](const std::string &unit) {
    if (unit == "byte" || unit == "bytes") fact(R"(["output","unit"])", "byte");
    if (unit == "unicode code point" || unit == "unicode code-point" || unit == "unicode code points")
      fact(R"(["output","unit"])", "unicode_code_point");
  };
  const auto finish = [&] {
    if (!words.empty() && !issues.contains(source))
      issues[source] = "Unresolved part of the clause: " + words.remainder();
    return true;
  };

  if (words.take(s.each)) {
    if (!words.take(s.file_ref)) {
      issues[source] = "Identify which input file supplies the records.";
      return finish();
    }
    input();
    ordered_records();
    if (!words.group(1).empty()) fact(R"(["input","domain"])", v5::ascii_text_domain);
    words.take(s.comma);
    if (!words.take(s.measurement)) return finish();
    measurement.push_back(source);
    fact(R"(["output","cardinality"])", "per_input_item");
    read_unit(words.group(1));
    while (!words.empty()) {
      if (words.take(s.record_unit)) read_unit(words.group(1));
      else if (words.take(s.order)) fact(R"(["output","order"])", "input");
      else if (words.take(s.output_format)) output();
      else if (fields.contains(R"(["output_type"])") && words.take(s.array_items)) {
        fact(R"(["output","port"])", "integers");
      } else break;
    }
    return finish();
  }
  if (words.take(s.input_file)) {
    input();
    if (!words.group(1).empty()) fact(R"(["input","domain"])", v5::ascii_text_domain);
    if (words.take(s.lf)) lf();
    if (words.take(s.other_separator)) {
      fact(R"(["input","record_framing"])", words.group(1) == "crlf" ? "crlf" : "cr");
      if (!issues.contains(source))
        issues[source] = "Only reviewed LF framing is available for this request.";
    }
    return finish();
  }
  if (words.take(s.read) || words.take(s.input_log) || words.take(s.header)) {
    input();
    words.take(s.one_per_line);
    words.take(s.comma);
    if (words.take(s.order)) ordered_records();
    return finish();
  }
  if (words.take(s.input_domain)) {
    fact(R"(["input","domain"])", v5::ascii_alphanumeric_records);
    return finish();
  }
  if (words.take(s.declare_unit)) {
    read_unit(words.group(1));
    return finish();
  }
  if (words.take(s.declare_order)) {
    fact(R"(["output","order"])", "input");
    return finish();
  }
  const bool lines = words.take(s.one_per_line);
  if (words.take(s.lf)) {
    input();
    lf();
    words.take(s.join);
    if (words.take(s.optional_tail)) tail();
    return finish();
  }
  if (lines) {
    input();
    ordered_records();
    return finish();
  }
  const bool blank = words.take(s.blank);
  if (blank || words.take(s.drop_blank)) {
    fact(R"(["input","blank_records"])", blank ? "include" : "discard");
    return finish();
  }
  if (words.take(s.tail_entity)) {
    if (words.take(s.tail_action)) tail();
    return finish();
  }
  if (words.take(s.trailing_entity)) {
    if (words.take(s.trailing_end)) {
      trailing();
      words.take(s.no_extra);
    }
    return finish();
  }
  if (words.take(s.empty_entity)) {
    if (words.take(s.empty_count)) {
      record_file_fact(empty_record_count, Json::number(0), source, issues);
      fact(R"(["input","empty_input"])", "zero_records");
      return finish();
    }
    return false;
  }
  if (words.take(s.replace)) {
    fact(R"(["output","replacement_policy"])", "replace_file");
    if (words.take(s.as_format)) {
      output();
      words.take(s.array_items);
      words.take(s.success);
    }
    if (words.take(s.join) && words.take(s.read_only)) access();
    return finish();
  }
  if (words.take(s.read_only) || words.take(s.input_paths)) {
    access();
    return finish();
  }
  if (words.take(s.output_action) || words.take(s.output_subject)) {
    if (!words.group(1).empty())
      record_file_fact(result_count, Json::number(integer_word(words.group(1))), source, issues);
    words.take(s.destination);
    if (words.take(s.output_format)) {
      output();
      if (words.take(s.output_count))
        record_file_fact(result_count, Json::number(integer_word(words.group(1))), source, issues);
      else
        words.take(s.array_items);
    }
    return finish();
  }
  if (words.take(s.format_space)) {
    json_layout.push_back(source);
    return finish();
  }
  return false;
}
} // namespace unllm::native::experiment
