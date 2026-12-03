#pragma once

#include "unllm/symbolic/common.h"

#include <array>
#include <map>
#include <vector>

namespace unllm::native::experiment {
struct FileFact {
  Json value;
  std::vector<std::string> sources;
};

using FileIssues = std::map<std::string, std::string>;
void record_file_fact(FileFact &fact, const Json &value, const std::string &source,
                      FileIssues &issues);

struct FileRequestFacts;

struct AlignedFileFacts {
  std::array<std::string, 3> arguments;
  FileFact item, match_stream, reject_unequal_lengths;
  std::vector<std::string> invocation_sources, purpose, validate_inputs, success, preserve_case;

  bool active() const { return !invocation_sources.empty(); }
  void declare(const std::string &clause, const std::string &source, FileIssues &issues);
  bool read(const std::string &clause, const std::string &source,
            FileRequestFacts &facts, FileIssues &issues);
  void complete(FileRequestFacts &facts, FileIssues &issues) const;
  Json roles() const;
};

// File transport and record-scope facts shared by measurements and positional
// reports. A clause may contribute several independent, scoped facts.
struct FileRequestFacts {
  AlignedFileFacts aligned;
  std::map<std::string, FileFact> fields;
  FileFact result_count, empty_record_count;
  FileFact transform, lexical_comparison, measurement_stream, trim_ends, collapse_runs;
  std::vector<std::string> measurement, output_sources, json_layout;
  std::vector<std::string> measurement_title, position_title, transform_scope, whitespace_scope,
      guarded_destination, zip_exclusions, cleaned_empty_output, guard_timing;

  bool read(const std::string &clause, const std::string &quote,
            const std::string &source, FileIssues &issues);
};
} // namespace unllm::native::experiment
