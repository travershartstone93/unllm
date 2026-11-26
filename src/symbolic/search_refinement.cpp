#include "search_refinement.h"
#include "../../experiments/algorithm_ir/search.h"

#include <map>
#include <set>

namespace unllm::native {
namespace {
using Fragments = std::map<std::string, Json>;

bool element_atom(const Json &expr) {
  return expr.is_array() && expr.size() == 2 &&
         (expr.at(0).text() == "int" ||
          (expr.at(0).text() == "var" && expr.at(1).text() == "element"));
}

bool arithmetic(const std::string &op) {
  return op == "add" || op == "mul" || op == "sub";
}

bool element_fragment(const Json &expr) {
  return expr.is_array() && expr.size() == 3 && arithmetic(expr.at(0).text()) &&
         element_atom(expr.at(1)) && element_atom(expr.at(2));
}

void collect_fragments(const Json &expr, Fragments &fragments) {
  if (!expr.is_array())
    return;
  if (expr.size() == 3 && expr.at(0).text() == "append") {
    const auto result = expr.at(2);
    if (element_fragment(result))
      fragments.emplace(canonical(result), result);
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

std::optional<std::string>
emit_fallback(const std::filesystem::path &repo, const std::filesystem::path &source,
              const std::string &original, Deadline deadline, const std::string &root,
              const std::string &fold_arguments, Json &evidence) {
  const auto insert = insertion_point(repo, source, original, deadline);
  if (!insert) {
    evidence.set("outcome", Json::string("unsupported_enumerator_source_layout"));
    return {};
  }
  std::string edited = original;
  // The target's existing state-independent expressions supply all operands.
  edited.insert(*insert,
      "    for (const auto &expression : expressions)\n"
      "      if (expression.is_array() && expression.size() == 3 &&\n"
      "          expression.at(0).text() == \"" + root + "\" &&\n"
      "          !refers_to_state(expression) && try_fragments({expression}" +
      fold_arguments + "))\n"
      "        return;\n");
  evidence.set("byte_insertion", Json::number(*insert));
  evidence.set("outcome", Json::string("source_candidate"));
  return edited;
}

Json donor_element_term(const Json &ir) {
  const auto functions = ir["functions"];
  if (functions.size() != 1)
    return {};
  const auto body = functions.at(0)["body"];
  if (body.size() != 1)
    return {};
  const auto loop = body.at(0);
  if (loop.size() != 4 || loop.at(0).text() != "each" ||
      loop.at(1).text() != "element")
    return {};
  Json term;
  for (const auto &statement : loop.at(3).items()) {
    if (statement.size() != 3 || statement.at(0).text() != "set" ||
        statement.at(1).text() != "state")
      continue;
    const auto update = statement.at(2);
    if (!term.null() || update.size() != 3 || update.at(0).text() != "add" ||
        canonical(update.at(1)) != R"(["var","state"])" ||
        !element_fragment(update.at(2)))
      return {};
    term = update.at(2);
  }
  return term;
}

bool donor_checks_pass(const Json &ir, const Json &donor, const Json &checks,
                       Deadline deadline) {
  using namespace algorithm;
  const auto program = decode(ir);
  std::set<Sequence> seen;
  for (const auto &example : donor["examples"].items())
    seen.insert(std::get<Sequence>(argument(example["input"], Type::sequence)));
  for (const auto &check : checks.items()) {
    fields_only(check, {"input", "output"});
    if (std::chrono::steady_clock::now() >= deadline)
      return false;
    const auto input = argument(check["input"], Type::sequence);
    if (!seen.insert(std::get<Sequence>(input)).second ||
        interpret(program, {input}) !=
            argument(check["output"], program.functions.back().result))
      return false;
  }
  return true;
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
  return emit_fallback(repo, source, original, deadline, root, "", evidence);
}

std::optional<std::string>
refine_search_recurrence(const Json &probe, const std::filesystem::path &repo,
                         const std::filesystem::path &source,
                         const std::string &original, Deadline deadline,
                         Json &evidence) {
  auto stop = [&](const char *why) -> std::optional<std::string> {
    evidence.set("outcome", Json::string(why));
    return {};
  };
  auto remaining = std::size_t{100000};
  const auto goal = probe["contract"], donor = probe["donor"], checks = probe["donor_checks"];
  if (!goal.is_object() || !donor.is_object() || !checks.is_array() ||
      checks.size() < 2 || checks.size() > 32)
    return stop("invalid_recurrence_evidence");

  const auto baseline = algorithm::synthesize_bounded(goal, remaining, deadline);
  evidence.set("baseline_status", baseline["status"]);
  evidence.set("baseline_visits", baseline["candidates"]);
  evidence.set("baseline_reason", baseline["reason"]);
  if (baseline["status"].text() != "exhausted" ||
      baseline["reason"].text() != "bounded grammar exhausted")
    return stop("no_demonstrated_grammar_gap");
  remaining -= static_cast<std::size_t>(baseline["candidates"].integer());

  const auto learned = algorithm::synthesize_bounded(donor, remaining, deadline);
  evidence.set("donor_status", learned["status"]);
  evidence.set("donor_visits", learned["candidates"]);
  evidence.set("donor_reason", learned["reason"]);
  if (learned["reason"].text() == "search budget reached")
    return stop("donor_search_budget_exhausted");
  if (learned["status"].text() != "candidate")
    return stop("installed_search_did_not_solve_donor");
  remaining -= static_cast<std::size_t>(learned["candidates"].integer());
  evidence.set("donor_ir_sha256", learned["ir_sha256"]);
  try {
    if (!donor_checks_pass(learned["ir"], donor, checks, deadline))
      return stop("donor_validation_failed");
  } catch (const Unsupported &error) {
    evidence.set("donor_validation_reason", Json::string(error.what()));
    return stop("donor_validation_failed");
  }
  evidence.set("donor_held_checks_passed", Json::number(checks.size()));
  const auto fragment = donor_element_term(learned["ir"]);
  if (fragment.null())
    return stop("donor_has_no_supported_term");
  evidence.set("donor_element_term", fragment);

  const auto proposal = algorithm::synthesize_recurrence_bounded(
      goal, remaining, deadline, fragment);
  evidence.set("proposal_visits", proposal["candidates"]);
  evidence.set("proposal_reason", proposal["reason"]);
  if (proposal["reason"].text() == "search budget reached")
    return stop("proposal_search_budget_exhausted");
  if (proposal["status"].text() != "candidate" ||
      proposal["method"].text() != "recurrence_search")
    return stop("donor_term_did_not_compose");
  const auto recurrence = proposal["recurrence"];
  const auto op = recurrence["operation"].text();
  const auto initial = recurrence["initial"].integer();
  if (!arithmetic(op) || !recurrence["initial"].is_integer() ||
      (initial != 0 && initial != 1))
    return stop("invalid_recurrence_proposal");
  evidence.set("selected_recurrence", recurrence);
  evidence.set("matched_ir_sha256", proposal["ir_sha256"]);
  return emit_fallback(repo, source, original, deadline, fragment.at(0).text(),
                       ", \"" + op + "\", " + std::to_string(initial) + ", true",
                       evidence);
}
} // namespace unllm::native
