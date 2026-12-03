#pragma once

#include "unllm/symbolic/common.h"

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

// File transport and record-scope facts shared by measurements and positional
// reports. A clause may contribute several independent, scoped facts.
struct FileRequestFacts {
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
