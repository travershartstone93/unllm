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
  std::vector<std::string> measurement, output_sources, json_layout;

  bool read(const std::string &clause, const std::string &source, FileIssues &issues);
};
} // namespace unllm::native::experiment
