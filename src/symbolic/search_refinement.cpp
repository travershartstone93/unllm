#include "search_refinement.h"
#include "../../experiments/algorithm_ir/search.h"

#include <map>

namespace unllm::native {
namespace {
using Fragments = std::map<std::string, Json>;

bool element_atom(const Json &expr) {
  return expr.is_array() && expr.size() == 2 &&
         (expr.at(0).text() == "int" ||
          (expr.at(0).text() == "var" && expr.at(1).text() == "element"));
}

void collect_fragments(const Json &expr, Fragments &fragments) {
  if (!expr.is_array())
    return;
  if (expr.size() == 3 && expr.at(0).text() == "append") {
    const auto result = expr.at(2);
    if (result.is_array() && result.size() == 3 &&
        element_atom(result.at(1)) && element_atom(result.at(2))) {
      const auto op = result.at(0).text();
      if (op == "add" || op == "mul" || op == "sub")
        fragments.emplace(canonical(result), result);
    }
  }
  for (const auto &child : expr.items())
    collect_fragments(child, fragments);
}

void witness_fragments(const Json &expr, const Fragments &from_trace,
                       Fragments &used) {
  if (!expr.is_array())
    return;
  auto found = from_trace.find(canonical(expr));
  if (found != from_trace.end())
    used.emplace(found->first, found->second);
  for (const auto &child : expr.items())
    witness_fragments(child, from_trace, used);
}

std::optional<std::size_t> insertion_point(const std::filesystem::path &repo,
                                           const std::filesystem::path &source,
                                           const std::string &bytes,
                                           Deadline deadline) {
  const auto ast = Process({"/usr/bin/clang++", "-std=c++20", "-fsyntax-only",
                            "-I", (repo / "include").string(), "-Xclang",
                            "-ast-dump=json", "-Xclang", "-ast-dump-filter",
                            "-Xclang", "Search::enumerate", source.string()},
                           repo.string(), 4 * 1024 * 1024).finish(deadline);
  if (ast.exit_code != 0 || ast.out.empty())
    return {};
  const auto decl = Json::parse(ast.out);
  if (decl["kind"].text() != "CXXMethodDecl" ||
      decl["name"].text() != "enumerate" ||
      decl["type"]["qualType"].text() != "void ()" ||
      decl["loc"]["file"].text() != source.string())
    return {};
  for (const auto &body : decl["inner"].items()) {
    if (body["kind"].text() != "CompoundStmt")
      continue;
    bool vector_in_scope = false;
    for (const auto &stmt : body["inner"].items()) {
      if (stmt["kind"].text() != "DeclStmt")
        continue;
      for (const auto &binding : stmt["inner"].items())
        vector_in_scope |= binding["kind"].text() == "VarDecl" &&
                           binding["name"].text() == "expressions" &&
                           binding["type"]["qualType"].text() == "std::vector<Json>";
    }
    const auto end = body["range"]["end"];
    const auto offset = end.contains("offset") ? end["offset"].integer() : -1;
    if (!vector_in_scope || offset <= 0 ||
        static_cast<std::size_t>(offset) >= bytes.size() || bytes[offset] != '}' ||
        end["tokLen"].integer() != 1)
      return {};
    const auto previous = bytes.rfind('\n', offset);
    if (previous == std::string::npos ||
        bytes.find_first_not_of(" \t", previous + 1) != static_cast<std::size_t>(offset))
      return {};
    return previous + 1;
  }
  return {};
}
} // namespace

std::optional<std::string>
refine_search_composition(const Json &goal, const std::filesystem::path &repo,
                          const std::filesystem::path &source,
                          const std::string &original, Deadline deadline,
                          Json &evidence) {
  auto stop = [&](const char *why) -> std::optional<std::string> {
    evidence.set("outcome", Json::string(why));
    return {};
  };
  constexpr std::size_t visit_limit = 100000;
  const auto baseline = algorithm::synthesize_bounded(goal, visit_limit, deadline);
  evidence.set("baseline_status", baseline["status"]);
  evidence.set("baseline_visits", baseline["candidates"]);
  if (baseline["status"].text() != "exhausted" ||
      baseline["reason"].text() != "bounded grammar exhausted")
    return stop("no_demonstrated_grammar_gap");
  evidence.set("parent_trace_sha256", Json::string(digest(baseline["counterexamples"])));
  Fragments fragments;
  for (const auto &witness : baseline["counterexamples"].items())
    for (const auto &function : witness["rejected_ir"]["functions"].items())
      collect_fragments(function["body"], fragments);
  evidence.set("trace_fragments", Json::number(fragments.size()));
  if (fragments.empty() || fragments.size() > 32)
    return stop("no_bounded_element_fragment_shortlist");
  const auto remaining = visit_limit -
                         static_cast<std::size_t>(baseline["candidates"].integer());
  const auto proposal = algorithm::synthesize_fragments_bounded(
      goal, remaining, deadline, [&](const Json &) {
        std::vector<Json> shortlist;
        for (const auto &item : fragments)
          shortlist.push_back(item.second);
        return shortlist;
      });
  evidence.set("composition_visits", proposal["candidates"]);
  evidence.set("composition_budget_remaining", Json::number(remaining));
  if (proposal["reason"].text() == "search budget reached")
    return stop("shared_repair_search_budget_exhausted");
  if (proposal["status"].text() != "candidate" ||
      proposal["method"].text() != "fragment_search")
    return stop("trace_fragments_did_not_compose");
  Fragments used;
  for (const auto &function : proposal["ir"]["functions"].items())
    witness_fragments(function["body"], fragments, used);
  if (used.size() != 1)
    return stop("composition_witness_not_unique");
  const auto fragment = used.begin()->second;
  const auto root = fragment.at(0).text();
  evidence.set("selected_fragment", fragment);
  evidence.set("selected_root", Json::string(root));
  evidence.set("matched_ir_sha256", proposal["ir_sha256"]);
  const auto insert = insertion_point(repo, source, original, deadline);
  if (!insert)
    return stop("unsupported_enumerator_source_layout");
  std::string edited = original;
  // Lower the inferred grammar root into a fallback over the target's own
  // expressions. The existing candidate tester still owns the budget.
  edited.insert(*insert,
      "    for (const auto &expression : expressions)\n"
      "      if (expression.is_array() && expression.size() == 3 &&\n"
      "          expression.at(0).text() == \"" + root + "\" &&\n"
      "          !refers_to_state(expression) && try_fragments({expression}))\n"
      "        return;\n");
  evidence.set("byte_insertion", Json::number(*insert));
  evidence.set("outcome", Json::string("source_candidate"));
  return edited;
}
} // namespace unllm::native
