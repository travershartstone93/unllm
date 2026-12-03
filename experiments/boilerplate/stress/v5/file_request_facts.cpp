#include "file_request_facts.h"

#include "file_clause.h"
#include "semantic_task.h"
#include <algorithm>
#include <array>
#include <regex>
#include <set>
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
const std::string line = R"((?:lines?|records?|rows?|labels?|codes?|scans?|entries|entry|items?|identifiers?|ids?|tokens?|pathnames?|names?))";
const std::string declared_line = R"((?:[a-z]+[- ]){0,2})" + line;
const std::string count = R"((one|two|three|four|five|six|seven|eight|[1-8]))";
const std::string positions = R"((?:line numbers?|record positions?|positions?|indices|indexes|integers?))";
const std::string file = R"((?:input(?: (?:file|text))?|file|manifest|log|sequence|list|[a-z]+ log))";

using Clause = FileClause;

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
  const std::regex blank{"(?:" + line + R"( (?:can|may) be (?:blank|empty)|(?:keep|include|retain) (?:blank|empty) )" +
      line + R"((?: in their (?:original|input) positions)?)" + ")"};
  const std::regex drop_blank{R"((?:skip|discard|ignore|drop) (?:blank|empty) )" + line};
  const std::regex include_tail{R"((?:count|include|keep|retain) (?:an? |the )?(?:final|last) )" + line +
      R"( without (?:an? |the )?(?:newline|final lf|terminator))"};
  const std::regex trailing_entity{R"((?:a |the )?(?:trailing|final) lf)"};
  const std::regex trailing_end{R"((?:terminates|ends) (?:the )?(?:current|last) (?:line|record))"};
  const std::regex no_extra{R"((?:and )?(?:does not add another|(?:adds no extra|does not (?:add|create) an extra) )" +
      line + ")"};
  const std::regex empty_entity{R"((?:a |an |the )?(?:zero-byte|empty) )" + file};
  const std::regex empty_count{R"((?:contains|has) (?:zero|0|no) )" + line};
};

struct RecordSyntax {
  const std::regex width_title{R"((?:build|make|create) an? (?:width|length) report for (?:the )?(?:display )?)"
      + line + R"((?: in (?:an? |the )?(?:[a-z-]+ )?archive)?)"};
  const std::regex index_title{R"((?:build|make|create) an? (?:[a-z]+(?:-[a-z]+)? ){0,2}index from (?:the )?input)"};
  const std::regex zip_records{R"((?:open|read) (?:the )?input as (?:a )?zip and (?:take|read|use) (?:the )?full (?:pathnames|paths)(?: that)? the archive reader reports for regular files,? in archive(?: entry)? order)"};
  const std::regex zip_retention{R"((?:keep|preserve|include) duplicates?(?: entries)? and (?:zero-length|empty) files)"};
  const std::regex zip_exclusions{R"((?:ignore|exclude|skip) directories and (?:symbolic links|symlinks))"};
  const std::regex lf_records{R"((?:read|load) (?:the )?)" + line +
      R"( in (?:file|input) order,? one per lf)"};
  const std::regex lf_boundaries{R"((?:keep|include) (?:blank|empty) )" + line +
      R"( and (?:count|include) (?:an? |the )?unterminated (?:last|final) )" + line};
  const std::regex case_transform{R"((?:for every|for each) )" + line +
      R"(,? (?:change|convert|map) ascii a (?:through|to) z to (lowercase|uppercase))"};
  const std::regex uppercase_range{R"(\bA (?:through|to) Z\b)"};
  const std::regex lowercase_range{R"(\ba (?:through|to) z\b)"};
  const std::regex record_scope{R"((?:for each|for every) )" + line + R"(,?)"};
  const std::regex clean_scope{R"((?:clean|normalize) each (?:reported )?)" + line +
      R"( separately(?: for display)?\s*:)"};
  const std::regex trim_ends{R"((?:remove|trim|strip) (?:leading and trailing ascii whitespace|ascii whitespace (?:at|from) both ends))"};
  const std::regex collapse_runs{R"((?:replace|collapse) (?:each|every) internal run of (ascii whitespace|whitespace|it) (?:with|to) (?:a single|one)(?: ordinary)? space)"};
  const std::regex whitespace_definition{R"((?:here )?(?:ascii )?whitespace (?:means|is|consists of) (.+))"};
  const std::regex keep_bytes{R"((?:keep|leave|preserve|copy) (?:all |every )?other bytes?(?: unchanged| as (?:it was|they were))?)"};
  const std::regex transformed_comparison{R"((?:compare|order) (?:the )?(?:resulting|transformed|cleaned) )" + line +
      R"( in unsigned (?:bytewise lexicographic|lexicographic byte) order)"};
  const std::regex cleaned_length{R"((?:return|report|give|write) the byte (?:length|size) of (?:each|every) (?:cleaned|transformed) )" +
      line + R"( in (?:the same|input|original) order(?:,? including zero for (?:a )?)" +
      line + R"( cleaned to empty)?)"};
  const std::regex zip_empty{R"((?:an?|the) (?:zip|archive) with no regular files (?:gives|returns|produces|yields) an? empty (?:list|array))"};
  const std::string byte_condition = "(?:reported regular-file pathname|" + line +
      ") contains a byte (?:above|greater than) 127";
  const std::regex reject_high_byte{"(?:reject (?:the )?(?:whole )?(?:file|input) with a nonzero exit if any " +
      byte_condition + "|if any " + byte_condition +
      ",? reject (?:the )?(?:whole )?(?:file|input) with a nonzero exit)"};
  const std::regex guarded_output{R"((?:in that case )?(?:leave|keep) (?:an |any )?existing (?:destination|output) intact and (?:leave |keep )?an absent (?:destination|output) absent(?: on rejection)?)"};
  const std::regex guard_timing{R"((?:check|validate) (?:every|each) )" + line +
      R"( before (?:producing|writing|generating) (?:the )?(?:report|output))"};
  const std::regex byte_guard_condition{R"(if any byte (?:is )?(?:above|greater than) 127)"};
  const std::regex reject_command{R"((?:reject (?:the )?(?:whole )?(?:input|file)|exit with (?:an error|a nonzero (?:status|exit))))"};
  const std::regex preserved{R"((?:an?|the) existing (?:destination|output) must (?:stay|remain) (?:untouched|intact|unchanged))"};
  const std::regex stays_absent{R"((?:an?|the) (?:missing|absent) (?:destination|output) must (?:stay|remain) (?:missing|absent))"};
  const std::regex source_report{R"((?:(?:our|the|a) [a-z-]+(?: [a-z-]+){0,3} )?(?:puts|writes|stores|provides))"};
  const std::regex one_record{"one " + line};
  const std::regex on_line{R"((?:on|in) (?:each|every) line|per line)"};
  const std::regex of_input{R"((?:of|in) (?:the )?input(?: file)?)"};
  const std::regex never_change{R"((?:never|do not) (?:change|modify|alter|overwrite) (?:the )?input(?: file)?)"};
  const std::regex success_intro{R"(on success,?)"};
  const std::regex distinct_create{R"((?:create or replace|replace or create) the distinct output (?:path|file))"};
  const std::regex with_json{R"(with a json array)"};
  const std::regex json_single{R"(containing (?:just|only) the (?:integer|position|index))"};
  const std::regex json_multiple{R"(containing the integers)"};
  const std::regex write_array{R"((?:write|save) the json array of integers)"};
  const std::regex to_distinct{R"(to the distinct output (?:path|file),?)"};
  const std::regex publication{R"(creating or replacing it|and create or replace it)"};
  const std::regex exit_zero{R"((?:, )?and exit (?:zero|0))"};
};

bool six_ascii_spaces(std::string terms) {
  const std::regex separator(R"(,? and |, *)");
  const std::set<std::string> expected{"space", "tab", "line feed", "vertical tab", "form feed", "carriage return"};
  std::set<std::string> stated;
  for (std::sregex_token_iterator item(terms.begin(), terms.end(), separator, -1), end; item != end; ++item)
    if (!stated.insert(item->str()).second) return false;
  return stated == expected;
}
} // namespace

bool FileRequestFacts::read(const std::string &text, const std::string &quote,
                            const std::string &source, FileIssues &issues) {
  static const Syntax s;
  static const RecordSyntax records;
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

  std::smatch value;
  const auto matches = [&](const std::regex &pattern) {
    return std::regex_match(text, value, pattern);
  };
  const auto read_record_clause = [&] {
    if (matches(records.width_title)) {
      measurement_title.push_back(source);
    } else if (matches(records.index_title)) {
      position_title.push_back(source);
    } else if (matches(records.zip_records)) {
      fact(R"(["input_type"])", "application/zip");
      fact(R"(["input","port"])", "strings");
      fact(R"(["input","cardinality"])", "sequence");
      ordered_records();
      fact(R"(["input","member_selection","pathname_bytes"])", "reported");
      fact(R"(["input","member_selection","filter"])", "regular_files");
      fact(R"(["input","member_selection","order"])", "archive_entry_order");
    } else if (matches(records.zip_retention)) {
      fact(R"(["input","member_selection","duplicates"])", "preserve");
      fact(R"(["input","member_selection","zero_length"])", "include");
    } else if (matches(records.zip_exclusions)) {
      zip_exclusions.push_back(source);
    } else if (matches(records.lf_records)) {
      input();
      lf();
      trailing();
    } else if (matches(records.lf_boundaries)) {
      fact(R"(["input","blank_records"])", "include");
      tail();
    } else if (matches(records.case_transform)) {
      const bool lower = value[1].str() == "lowercase";
      if (!std::regex_search(quote, lower ? records.uppercase_range : records.lowercase_range))
        issues[source] = "The cited range does not specify the input letters for this conversion.";
      else
        record_file_fact(transform, Json::string(lower ? "ascii_lowercased_record_sequence"
                                                        : "ascii_uppercased_record_sequence"), source, issues);
    } else if (matches(records.whitespace_definition)) {
      if (six_ascii_spaces(value[1].str())) whitespace_scope.push_back(source);
      else issues[source] = "Review the full ASCII whitespace definition. It differs from the six-byte rule.";
    } else if (matches(records.keep_bytes)) {
      transform_scope.push_back(source);
    } else if (matches(records.transformed_comparison)) {
      record_file_fact(lexical_comparison, Json::string("lexicographic_stored_bytes"), source, issues);
    } else if (matches(records.cleaned_length)) {
      measurement.push_back(source);
      record_file_fact(measurement_stream, Json::string(v5::transformed_records), source, issues);
      fact(R"(["output","cardinality"])", "per_input_item");
      fact(R"(["output","unit"])", "byte");
      fact(R"(["output","order"])", "input");
      transform_scope.push_back(source);
    } else if (matches(records.zip_empty)) {
      cleaned_empty_output.push_back(source);
    } else if (matches(records.reject_high_byte)) {
      fact(R"(["input","record_guard"])", unllm::native::ascii_byte_records);
    } else if (matches(records.guard_timing)) {
      guard_timing.push_back(source);
    } else if (matches(records.guarded_output)) {
      guarded_destination.push_back(source);
    } else return false;
    return true;
  };
  if (read_record_clause()) return true;

  // Reader declarations and guard/publication statements use the same
  // clause cursor as the transport facts below.
  if (words.take(records.source_report)) {
    if (words.take(records.one_record) && words.take(records.on_line) && words.take(records.of_input)) {
      input();
      ordered_records();
    } else issues[source] = "Identify the input and its record boundary.";
    return finish();
  }
  if (words.take(records.byte_guard_condition)) {
    words.take(s.comma);
    if (words.take(records.reject_command))
      fact(R"(["input","record_guard"])", unllm::native::ascii_byte_records);
    else issues[source] = "Specify a rejection action for the byte limit.";
    return finish();
  }
  if (words.take(records.preserved)) {
    if (words.join() && words.take(records.stays_absent)) guarded_destination.push_back(source);
    else issues[source] = "Specify what happens when the destination does not exist.";
    return finish();
  }
  {
    Clause publication(text);
    const bool success = publication.take(records.success_intro);
    const bool creates = publication.take(records.distinct_create);
    const bool writes = !creates && publication.take(records.write_array);
    if (creates || writes || success) {
      const bool destination = creates ? publication.take(records.with_json)
                                      : writes && publication.take(records.to_distinct) &&
                                            publication.take(records.publication);
      const bool singleton = creates && destination && publication.take(records.json_single);
      const bool transport = destination && (!creates || singleton || publication.take(records.json_multiple));
      if (transport && publication.take(records.exit_zero) && publication.empty()) {
        output();
        fact(R"(["output","replacement_policy"])", "replace_file");
        if (singleton) record_file_fact(result_count, Json::number(1), source, issues);
      } else {
        issues[source] = "Review the exact output and success action: " + publication.remainder();
      }
      return true;
    }
  }
  {
    Clause transform_clause(text);
    const bool scoped = transform_clause.take(records.clean_scope) ||
                        transform_clause.take(records.record_scope);
    const auto read_transform_atom = [&] {
      if (transform_clause.take(records.trim_ends))
        record_file_fact(trim_ends, Json::string("ascii_whitespace"), source, issues);
      else if (transform_clause.take(records.collapse_runs))
        record_file_fact(collapse_runs, Json::string(transform_clause.group(1) == "ascii whitespace"
            ? "ascii_whitespace" : "same_whitespace"), source, issues);
      else return false;
      return true;
    };
    if (read_transform_atom()) {
      while (!transform_clause.empty() && transform_clause.join()) {
        if (!read_transform_atom()) {
          issues[source] = "Specify the next per-record action: " + transform_clause.remainder();
          break;
        }
      }
      if (!transform_clause.empty() && !issues.contains(source))
        issues[source] = "Unresolved part of the per-record action: " + transform_clause.remainder();
      return true;
    }
    if (scoped && transform_clause.empty()) {
      issues[source] = "Specify the per-record action.";
      return true;
    }
  }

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
  const auto read_boundary = [&] {
    const bool blank = words.take(s.blank);
    if (blank || words.take(s.drop_blank)) {
      fact(R"(["input","blank_records"])", blank ? "include" : "discard");
    } else if (words.take(s.include_tail)) {
      tail();
    } else if (words.take(s.tail_entity)) {
      if (words.take(s.tail_action)) tail();
      else issues[source] = "Specify how to count an unterminated final record.";
    } else if (words.take(s.trailing_entity)) {
      if (words.take(s.trailing_end)) {
        trailing();
        words.take(s.no_extra);
      } else if (words.take(s.no_extra)) {
        trailing();
      } else issues[source] = "Specify whether the final LF adds a record.";
    } else if (words.take(s.empty_entity)) {
      if (!words.take(s.empty_count)) return false;
      record_file_fact(empty_record_count, Json::number(0), source, issues);
      fact(R"(["input","empty_input"])", "zero_records");
    } else return false;
    return true;
  };
  if (read_boundary()) {
    while (!words.empty() && words.join()) {
      if (!read_boundary()) {
        issues[source] = "Specify the next record boundary: " + words.remainder();
        break;
      }
    }
    return finish();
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
  if (words.take(s.read_only) || words.take(records.never_change) || words.take(s.input_paths)) {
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
