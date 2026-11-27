#pragma once
#include "job_files.h"
#include "sqlite_statement.h"
#include <optional>

namespace v5 {
struct ComparisonAttempt {
  std::int64_t serial;
  int ordinal;
};

struct CommittedArm {
  int ordinal;
  std::string receipt;
};

class ComparisonHistory {
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};
  void exec(const char *sql) const;
  void changed(Stmt &stmt) const;

public:
  ComparisonHistory(const fs::path &file, const Json &identity, bool resume);
  std::optional<CommittedArm> committed(const std::string &case_id,
                                        const std::string &arm) const;
  ComparisonAttempt begin(const std::string &case_id, const std::string &arm);
  void child_started(ComparisonAttempt attempt, pid_t pid);
  void seal(ComparisonAttempt attempt, const std::string &receipt, bool cancelled);
  void pause();
  std::string final_receipt() const;
  void publish(const std::string &receipt);
  Json stats() const;
};
} // namespace v5
