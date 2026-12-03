#pragma once
#include "goal_draft_review.h"
#include <map>
#include <string_view>

namespace unllm::native::experiment {
inline constexpr char file_profile_selection[] = "Explicit file-to-file task selection";
enum class Branch { pending, active, inactive };
Json field_parent(Json goal, const Json &path);
Branch branch_state(const Json &goal, const Json &condition);
void check_field_path(const Json &path);
struct ApplicabilityCounts {
  std::size_t recomputed = 0, reused = 0, inherited = 0;
  std::size_t branches_recomputed = 0, branches_reused = 0, full_fallbacks = 0;
};

// One session with an immutable registry. Only the validated question
// predicates are cached. The draft review and approval hashes stay independent.
class QuestionApplicability {
public:
  explicit QuestionApplicability(bool reuse = false) : reuse_(reuse) {}
  void set_goal(const Json &goal, bool answer_update = false);
  bool profile(const Json &descriptor);
  bool target_available(const Json &descriptor);
  Branch branch(const Json &descriptor);
  ApplicabilityCounts counts() const { return counts_; }

private:
  enum class Check { profile, target, branch };
  struct Entry {
    std::string field;
    int result;
    std::size_t generation;
  };
  int evaluate(const Json &descriptor, Check check);
  bool reuse_, known_update_ = false;
  std::size_t generation_ = 0;
  Json goal_;
  ApplicabilityCounts counts_;
  std::map<std::pair<std::string, Check>, Entry> entries_;
};

Json file_goal_options(const Json &registry, const Json &draft,
                       QuestionApplicability *applicability = nullptr);
Json select_file_goal(const Json &registry, const Json &draft);
Json apply_file_position_reading(const Json &draft, const Json &reading);
Json link_file_question(const Json &registry, const Json &draft,
                        const std::string &question_id, const std::string &source_id);
Json file_source_review_options(const Json &review);
Json file_format_source_links(const Json &review);
Json revise_file_format_sources(const Json &draft, const Json &selections);
Json reopen_file_sources(const Json &draft);
Json confirm_file_source(const Json &draft, const std::string &source_id,
                         const Json &field_paths, const Json &amendment = {});
Json imported_file_field_options(const Json &registry, const Json &review);
Json link_imported_file_field(const Json &registry, const Json &draft,
                              const std::string &question_id, const std::string &source_id);
Json revise_file_goal(const Json &registry, const Json &draft, const Json &proposed);
Json guide_draft(const Json &registry, const Json &draft,
                 const ReadSubmission &answer = {},
                 std::string_view revise = {},
                 QuestionApplicability *applicability = nullptr);
} // namespace unllm::native::experiment
