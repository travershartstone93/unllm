#include "repository_task.h"
#include "catalog_snapshot.h"
#include "dispatch_repair.h"
#include "search_refinement.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string_view>

namespace unllm::native {
namespace {
namespace fs = std::filesystem;

ProcessResult run(const std::vector<std::string> &args, const fs::path &cwd,
                  Deadline deadline) {
  return Process(args, cwd.string(), 512 * 1024).finish(deadline);
}

ProcessResult git(const fs::path &repo, std::vector<std::string> args,
                  Deadline deadline) {
  args.insert(args.begin(), {"/usr/bin/git", "--no-optional-locks", "-c",
                             "core.fsmonitor=false"});
  return run(args, repo, deadline);
}

void require(bool condition, const char *why) {
  if (!condition)
    throw Unsupported(why);
}

bool is_hex_commit(std::string_view value) {
  return value.size() == 40 &&
         value.find_first_not_of("0123456789abcdef") == value.npos;
}

std::set<std::string> words(const std::string &text) {
  auto input = key(text);
  std::set<std::string> result;
  for (auto &c : input)
    if (c < 'a' || c > 'z')
      c = ' ';
  for (std::istringstream tokens(input); tokens >> input;)
    if (input.size() >= 4)
      result.insert(input);
  return result;
}

Json search_catalog(const std::string &text) {
  const auto *root = std::getenv("CORPUS_ROOT");
  const auto *pin = std::getenv("UNLLM_MAINTENANCE_CATALOG_SHA256");
  require(root && *root && pin && *pin, "Provide the maintenance catalog and its manifest pin");
  auto bundle = fs::canonical(fs::path(root) / "boilerplate/active");
  if (!fs::is_regular_file(bundle / "SHA256SUMS") &&
      fs::is_regular_file(bundle / "manifest.json"))
    bundle = capture_reviewed_catalog(bundle).bundle;
  const auto manifest = read_file(bundle / "SHA256SUMS", 2 * 1024 * 1024);
  require(sha256(manifest) == pin, "Maintenance catalog pin mismatch");
  const auto cards = read_file(bundle / "components.json", 4 * 1024 * 1024);
  const auto cards_pin = sha256(cards);
  const auto expected_line = cards_pin + "  components.json\n";
  require(("\n" + manifest).find("\n" + expected_line) != std::string::npos,
          "Component metadata does not match the pinned catalog");
  const auto catalog = Json::parse(cards);
  require(catalog.is_array() && catalog.size() <= 10000, "Unsupported component catalog size");

  const auto query = words(text);
  std::vector<std::pair<std::size_t, std::string>> scores;
  for (const auto &card : catalog.items()) {
    const auto id = required_text(card, "id");
    const auto terms = words(id + " " + card["description"].text() + " " +
                             card["outputs"].dump());
    const auto score = std::count_if(query.begin(), query.end(),
                                     [&](const auto &term) { return terms.contains(term); });
    if (score)
      scores.emplace_back(score, id);
  }
  std::sort(scores.begin(), scores.end(), [](const auto &a, const auto &b) {
    return a.first == b.first ? a.second < b.second : a.first > b.first;
  });
  auto hits = Json::array();
  for (std::size_t i = 0; i < std::min<std::size_t>(8, scores.size()); ++i) {
    auto hit = Json::object();
    hit.set("id", Json::string(scores[i].second));
    hit.set("terms_matched", Json::number(scores[i].first));
    hits.push(hit);
  }
  auto result = Json::object();
  result.set("manifest_sha256", Json::string(pin));
  result.set("components_sha256", Json::string(cards_pin));
  result.set("components_searched", Json::number(catalog.size()));
  result.set("method", Json::string("component_term_overlap"));
  result.set("hits", hits);
  return result;
}

std::string schema_anchor(const std::string &observed) {
  // A versioned interface name from the observation can identify its decoder.
  static const std::regex schema(R"([a-zA-Z0-9_-]+(?:\.[a-zA-Z0-9_-]+)+/[0-9]+)");
  std::smatch match;
  return std::regex_search(observed, match, schema) ? match.str() : "";
}

std::vector<std::string> source_matches(const fs::path &repo, const std::string &base,
                                        const std::string &anchor, Deadline deadline) {
  if (anchor.empty())
    return {};
  auto found = git(repo, {"grep", "-I", "-F", "-z", "-l", "-e", anchor, base,
                         "--", "*.cpp", "*.cc", "*.h", "*.hpp"}, deadline);
  require(found.exit_code == 0 || found.exit_code == 1, "Git source search failed");
  std::istringstream paths(found.out);
  std::vector<std::string> result;
  const auto prefix = base + ":";
  for (std::string record; std::getline(paths, record, '\0');) {
    require(record.starts_with(prefix), "Unexpected Git source match");
    if (result.size() == 16)
      throw ResourceLimit("Maintenance source search matched more than 16 files");
    result.push_back(record.substr(prefix.size()));
  }
  return result;
}

void write_file(const fs::path &path, const std::string &bytes) {
  std::ofstream out(path, std::ios::binary);
  if (!(out << bytes) || !(out.flush()))
    throw std::runtime_error("Cannot write maintenance artifact");
}

fs::path create_job(const fs::path &artifacts, const fs::path &repo) {
  const auto path = fs::weakly_canonical(artifacts);
  const auto relative = path.lexically_relative(repo);
  require(!relative.empty() && *relative.begin() == "..",
          "Maintenance artifacts must be outside the inspected checkout");
  fs::create_directories(path);
  auto pattern = (path / "maintenance-XXXXXXXX").string();
  if (!mkdtemp(pattern.data()))
    throw std::runtime_error("Cannot create maintenance job");
  return pattern;
}

// Accept only a single insertion of ordinary C++ punctuation in the probed file.
std::optional<std::string> repair(const std::string &bytes,
                                  const ProcessResult &compile,
                                  const fs::path &source) {
  if (compile.exit_code != 1)
    return {};
  const auto prefix = "fix-it:\"" + source.string() + "\":";
  static const std::regex insertion(
      R"re(\{([1-9][0-9]{0,6}):([1-9][0-9]{0,6})-\1:\2\}:"([;,:(){}])")re");
  std::istringstream diagnostics(compile.err);
  std::optional<std::string> fixed;
  for (std::string line; std::getline(diagnostics, line);) {
    if (!line.starts_with("fix-it:"))
      continue;
    if (fixed || !line.starts_with(prefix))
      return {};
    line.erase(0, prefix.size());
    std::smatch match;
    if (!std::regex_match(line, match, insertion))
      return {};
    const auto target_row = std::stoi(match[1].str());
    std::size_t begin = 0;
    for (int row = 1; row < target_row && begin != std::string::npos; ++row) {
      begin = bytes.find('\n', begin);
      if (begin != std::string::npos)
        ++begin;
    }
    if (begin == std::string::npos)
      return {};
    const auto position = begin + std::stoi(match[2].str()) - 1;
    const auto end = bytes.find('\n', begin);
    if (position > (end == std::string::npos ? bytes.size() : end))
      return {};
    fixed = bytes;
    fixed->insert(position, match[3].str());
  }
  return fixed;
}

ProcessResult syntax(const fs::path &repo, const fs::path &original,
                     const fs::path &input, Deadline deadline) {
  return run({"/usr/bin/clang++", "-std=c++20", "-fsyntax-only",
              "-fno-color-diagnostics", "-fdiagnostics-parseable-fixits",
              "-ferror-limit=1", "-I", (repo / "include").string(), "-iquote",
              original.parent_path().string(), input.string()}, repo, deadline);
}
} // namespace

Json build_repository_task(const Json &spec, const fs::path &artifacts,
                           Deadline deadline) {
  fields_only(spec, {"program", "checkout", "base_commit", "issue", "deliverable"});
  require(required_text(spec, "checkout") == ".", "Run maintenance from the requested checkout");
  const auto base = required_text(spec, "base_commit");
  require(is_hex_commit(base), "Repository maintenance requires a full pinned Git commit");
  const auto issue = spec["issue"];
  fields_only(issue, {"id", "observed", "requested_change", "obligations", "scope", "probe"});
  const auto id = required_text(issue, "id");
  const auto observed = required_text(issue, "observed");
  const auto change = required_text(issue, "requested_change");
  required_text(issue, "scope");
  require(issue["obligations"].is_array() && issue["obligations"].size() > 0,
          "Provide the maintenance obligations");
  for (const auto &obligation : issue["obligations"].items())
    require(obligation.is_string() && !obligation.text().empty(), "Invalid maintenance obligation");
  const auto deliverable = spec["deliverable"];
  fields_only(deliverable, {"kind", "path_under_artifacts", "verification"});
  require(required_text(deliverable, "kind") == "unified_git_diff" &&
              required_text(deliverable, "path_under_artifacts") == "change.diff",
          "Use change.diff as the unified Git diff deliverable");
  required_text(deliverable, "verification");
  std::string probe_kind;
  Json algorithm_probe;
  Json dispatch_probe;
  auto anchor = schema_anchor(observed);
  if (issue.contains("probe")) {
    const auto probe = issue["probe"];
    probe_kind = required_text(probe, "kind");
    if (probe_kind == "algorithm_composition") {
      fields_only(probe, {"kind", "source_anchor", "contract"});
      require(probe["contract"].is_object(), "Algorithm composition requires a typed witness contract");
      algorithm_probe = probe;
    } else if (probe_kind == "algorithm_recurrence") {
      fields_only(probe, {"kind", "source_anchor", "contract", "donor", "donor_checks"});
      algorithm_probe = probe;
    } else if (probe_kind == "missing_dispatch") {
      fields_only(probe, {"kind", "tool", "command"});
      const auto tool = required_text(probe, "tool");
      require(dispatch_identifier(tool) &&
                  dispatch_identifier(required_text(probe, "command")),
              "Use an existing native executable name and one subcommand");
      anchor = tool + " ";
      dispatch_probe = probe;
    } else {
      fields_only(probe, {"kind", "source_anchor"});
      require(probe_kind == "cpp_syntax", "Unsupported maintenance probe");
    }
    if (dispatch_probe.null())
      anchor = required_text(probe, "source_anchor");
    require(anchor.size() <= 200 && anchor.find('\n') == std::string::npos &&
                anchor.find('\r') == std::string::npos,
            "Provide a single bounded source anchor");
  }

  const auto repo = fs::canonical(".");
  const auto root = git(repo, {"rev-parse", "--show-toplevel"}, deadline);
  require(root.exit_code == 0 && root.out == repo.string() + "\n",
          "Run maintenance from the root of a Git checkout");
  const auto head = git(repo, {"rev-parse", "HEAD"}, deadline);
  require(head.exit_code == 0 && head.out == base + "\n", "Maintenance checkout pin mismatch");
  const auto dirty = git(repo, {"status", "--porcelain=v1", "--untracked-files=normal"}, deadline);
  require(dirty.exit_code == 0 && dirty.out.empty(), "Maintenance checkout must be clean");

  auto out = Json::object();
  out.set("route", Json::string("repository_maintenance"));
  out.set("base_commit", Json::string(base));
  out.set("issue", Json::string(id));
  out.set("source_anchor", Json::string(anchor));
  out.set("source_search_method", Json::string("fixed_anchor_in_tracked_cpp_at_base_commit"));
  auto paths = source_matches(repo, base, anchor, deadline);
  if (!dispatch_probe.null()) {
    const auto tool = dispatch_probe["tool"].text();
    std::erase_if(paths, [&](const std::string &path) {
      const fs::path file(path);
      return file.stem() != tool ||
             (file.extension() != ".cpp" && file.extension() != ".cc");
    });
  }
  auto sources = Json::array();
  std::string original;
  for (const auto &path : paths) {
    auto blob = git(repo, {"show", base + ":" + path}, deadline);
    require(blob.exit_code == 0, "Cannot inspect pinned source");
    auto source = Json::object();
    source.set("path", Json::string(path));
    source.set("sha256", Json::string(sha256(blob.out)));
    sources.push(source);
    if (paths.size() == 1)
      original = std::move(blob.out);
  }
  out.set("source_inspected", sources);
  out.set("catalog_lookup", search_catalog(observed + " " + change));
  out.set("runtime_model_calls", Json::number(0));
  auto status = [&](const char *state, const char *stage, const char *diagnostic) {
    out.set("status", Json::string(state));
    out.set("patch_attempt", Json::string(stage));
    out.set("text", Json::string(diagnostic));
    return out;
  };
  if (probe_kind.empty())
    return status("unsupported", "missing_semantic_patch_constructor",
                  "Native maintenance can apply a bounded compiler insertion but cannot construct this behavioral change");
  if (paths.size() != 1)
    return status("unsupported", "source_not_unique", "The source anchor must identify one tracked file");
  const auto &path = paths.front();
  const auto source = repo / path;
  require(path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-") ==
              path.npos &&
              (source.extension() == ".cpp" || source.extension() == ".cc") &&
              fs::canonical(source) == source && fs::is_regular_file(source),
          "Compiler maintenance requires a regular tracked C++ translation unit");
  require(read_file(source, 512 * 1024) == original,
          "Working translation unit differs from its pinned blob");
  std::optional<std::string> fixed;
  if (!algorithm_probe.null()) {
    require(path == "experiments/algorithm_ir/search.cpp",
            "Algorithm composition requires the native search translation unit");
    auto evidence = Json::object();
    if (probe_kind == "algorithm_recurrence")
      fixed = refine_search_recurrence(algorithm_probe, repo, source, original,
                                       deadline, evidence);
    else
      fixed = refine_search_composition(algorithm_probe["contract"], repo, source,
                                        original, deadline, evidence);
    out.set("repair_evidence", evidence);
    if (!fixed)
      return status("unsupported", "no_supported_composition",
                    "The search evidence did not justify an admissible composition edit");
  } else if (!dispatch_probe.null()) {
    auto evidence = Json::object();
    fixed = repair_missing_dispatch(dispatch_probe, repo, source, original,
                                    deadline, evidence);
    out.set("repair_evidence", evidence);
    if (!fixed)
      return status("unsupported", "no_supported_dispatch_edit",
                    "Source evidence did not justify a bounded dispatch edit");
  } else {
    const auto initial = syntax(repo, source, source, deadline);
    out.set("compiler_initial_exit", Json::number(initial.exit_code));
    fixed = repair(original, initial, source);
    if (!fixed)
      return status("unsupported", "no_single_safe_compiler_insertion",
                    "Compiler provided no unambiguous supported insertion");
  }

  const auto job = create_job(artifacts, repo);
  write_file(job / "before.cpp", original);
  write_file(job / "after.cpp", *fixed);
  const auto checked = syntax(repo, source, job / "after.cpp", deadline);
  out.set("compiler_candidate_exit", Json::number(checked.exit_code));
  if (checked.exit_code)
    return status("unsupported", "compiler_rejected_candidate", "The repaired translation unit did not compile");
  if (!dispatch_probe.null()) {
    const auto bound = binds_documented_dispatch(dispatch_probe["command"].text(),
                                                 repo, source, job / "after.cpp", deadline);
    out["repair_evidence"].set("handler_binding_verified", Json::boolean(bound));
    if (!bound)
      return status("unsupported", "unverified_dispatch_binding",
                    "The new call did not bind to a local handler definition");
  }
  const auto diff = git(job, {"diff", "--no-index", "--no-ext-diff", "--no-textconv",
                             "--color=never", "--", "before.cpp", "after.cpp"}, deadline);
  const auto hunk = diff.out.find("\n@@ ");
  require(diff.exit_code == 1 && hunk != diff.out.npos, "Could not construct unified diff");
  const auto patch = "diff --git a/" + path + " b/" + path + "\n--- a/" + path +
                     "\n+++ b/" + path + diff.out.substr(hunk);
  const auto target = job / "change.diff";
  write_file(target, patch);
  require(git(repo, {"apply", "--check", "--", target.string()}, deadline).exit_code == 0,
          "Compiler patch does not apply to the pinned checkout");
  out.set("patch_sha256", Json::string(sha256(patch)));
  out.set("patch_path", Json::string(target.string()));
  out.set("normal_build_verified", Json::boolean(false));
  if (probe_kind == "algorithm_recurrence")
    return status("candidate", "search_recurrence_emitted",
                  "Recurrence candidate emitted for normal build and independent review");
  if (probe_kind == "algorithm_composition")
    return status("candidate", "search_composition_emitted",
                  "Search candidate emitted for normal build and independent review");
  if (probe_kind == "missing_dispatch")
    return status("candidate", "dispatch_candidate_emitted",
                  "Dispatch candidate emitted for normal build and independent review");
  return status("candidate", "compiler_insertion_emitted",
                "Compiler candidate emitted for normal build and independent review");
}
} // namespace unllm::native
