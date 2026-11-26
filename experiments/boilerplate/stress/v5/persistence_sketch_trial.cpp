#include "transfer_support.h"
#include "unllm/symbolic/behaviour_job.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <string_view>

namespace {
using namespace v5;
using Clock = std::chrono::steady_clock;

const fs::path root = UNLLM_SOURCE_DIR;
const auto study_path =
    root / "experiments/boilerplate/stress/v5/sketches/persistence-study.json";
const auto catalog_path = root / "data/behaviour_operators.json";
constexpr std::string_view study_pin =
    "23effb0d893266ec315af8cc66ab63cfedea58fb01a027dafdf1aefee1493bad";
constexpr std::string_view catalog_pin =
    "c7361adf144673c4671ac1342ae4fe0c4fef1893308f07e9eec068faf450ac0f";

std::string pinned_bytes(const fs::path &path, std::string_view pin) {
  auto bytes = read_file(path);
  if (sha256(bytes) != pin)
    throw Unsupported("Frozen input digest changed: " +
                      path.filename().string());
  return bytes;
}

void verify_runtime() {
  for (const auto &[path, pin] :
       {std::pair{
            "src/symbolic/behaviour_emit.cpp",
            "e711fc3faa697b2bac6ea821a8a7e4e7e85105fdda3ddc268f54254b79c62d6a"},
        {"resources/targets/behaviour/widgets.cpp.inc",
         "cfc9b80237f524124c83922907ffce64ab323c211ccceb7f26e3205904017785"},
        {"resources/targets/behaviour/gui_driver.cpp",
         "8f2c3c281bb76aea39c1dd7818a4e80be4617be29975f35adbec78fa137e9644"},
        {"resources/targets/behaviour/gui_events.h",
         "e03135dbd1bb117d5b5cc29077192f778eb3c7c9f84a79136f4dfff55162471b"}})
    pinned_bytes(root / path, pin);
}

Json strings(const Args &names) {
  auto list = Json::array();
  for (const auto &name : names)
    list.push(Json::string(name));
  return list;
}

struct Owner {
  std::string field, schema_sha256;
  bool operator==(const Owner &) const = default;
};

struct Task {
  Owner owner;
  std::string action, effect, path_policy, goal;
  Json graph;
};

std::string schema_digest(const Json &state_field) {
  auto schema = state_field.clone();
  schema.erase("initial");
  return digest(schema);
}

Task select_task(const BehaviourSpec &spec, const Json &catalog) {
  const auto state = spec.state();
  for (auto action : spec.actions().items()) {
    const auto effect = action["effect"].text();
    if (effect != "save" && effect != "save_as")
      continue;
    const auto owner = required_text(action, "state");
    const auto field = state[owner];
    const auto type = field["type"].text();
    if (type != "text" && type != "records")
      continue;
    const auto definition = catalog["effects"][effect];
    return {{owner, schema_digest(field)},
            required_text(action, "id"),
            effect,
            effect == "save" ? "remembered_or_prompt" : "prompt_new",
            required_text(definition, "goal"),
            catalog["graphs"][required_text(definition, "graph")]};
  }
  throw Unsupported("Expected an eligible persistence action");
}

struct Budget {
  std::size_t expansion_limit, construction_limit;
  Deadline deadline;
  std::size_t construction_attempts = 0;
  Json expansion_trace = Json::array(), proposal_trace = Json::array();

  void charge(std::string_view kind, std::string_view choice) {
    if (Clock::now() >= deadline)
      throw ResourceLimit("Study deadline exhausted");
    if (expansion_trace.size() >= expansion_limit)
      throw ResourceLimit("Expansion budget exhausted");
    auto row = Json::object();
    row.set("kind", Json::string(std::string(kind)));
    row.set("choice", Json::string(std::string(choice)));
    expansion_trace.push(row);
  }

  void begin_construction() {
    if (Clock::now() >= deadline || construction_attempts >= construction_limit)
      throw ResourceLimit("Checked construction budget exhausted");
    ++construction_attempts;
  }

  void record(const std::string &route, const Args &steps,
              const std::string &detail) {
    auto entry = Json::object();
    entry.set("route", Json::string(route));
    entry.set("steps", strings(steps));
    entry.set("status", Json::string(detail.empty() ? "admitted" : "refused"));
    if (!detail.empty())
      entry.set("detail", Json::string(detail));
    proposal_trace.push(entry);
  }
};

// Traverse the ordinary effect prerequisite graph with no saved composition.
Args primitive_steps(const Task &task, Budget &budget) {
  Args steps;
  std::set<std::string> visiting, done;
  const auto visit = [&](auto &&visit, const std::string &condition) -> void {
    if (done.contains(condition))
      return;
    if (!task.graph.contains(condition) || !visiting.insert(condition).second)
      throw Unsupported("Missing or cyclic effect prerequisite");
    const auto operation = task.graph[condition];
    if (!operation.null()) {
      budget.charge("primitive_operation", condition);
      for (auto prerequisite : operation.at(1).items())
        visit(visit, prerequisite.text());
      steps.push_back(operation.at(0).text());
    }
    visiting.erase(condition);
    done.insert(condition);
  };
  visit(visit, task.goal);
  return steps;
}

struct OperatorRole {
  std::string_view role, operation, path_policy;
};

// Role vocabulary for the source-reviewed operators. The native DAG still
// checks which operations can realize the particular effect.
constexpr std::array operators{
    OperatorRole{"encode", "encode_state", ""},
    OperatorRole{"select_path", "choose_existing_or_save",
                 "remembered_or_prompt"},
    OperatorRole{"select_path", "choose_save", "prompt_new"},
    OperatorRole{"publish", "write_atomic_utf8", ""},
    OperatorRole{"record_destination", "remember_path", ""},
    OperatorRole{"mark_snapshot", "mark_saved", ""}};

bool supports(const OperatorRole &op, const Task &task) {
  return (op.path_policy.empty() || op.path_policy == task.path_policy) &&
         std::ranges::any_of(task.graph.members(), [&](const auto &entry) {
           const auto &node = entry.second;
           return !node.null() && node.at(0).text() == op.operation;
         });
}

enum class Lifetime { invocation, shared };

struct HoleBinding {
  OperatorRole provider;
  Owner owner;
  Lifetime lifetime = Lifetime::invocation;
};

using Bindings = std::vector<HoleBinding>;

Bindings bind_sketch(const Task &task, const Json &holes, Budget &budget) {
  Bindings bound;
  for (auto hole : holes.items()) {
    const auto role = required_text(hole, "role");
    bool matched = false;
    for (const auto &op : operators) {
      if (op.role != role)
        continue;
      budget.charge("sketch_hole_binding", op.operation);
      if (!supports(op, task))
        continue;
      bound.push_back({op, task.owner});
      matched = true;
      break;
    }
    if (!matched)
      throw Unsupported("Unfilled mandatory hole: " + role);
  }
  return bound;
}

Args expand_sketch(const Task &task, const Json &holes,
                   const Bindings &bindings) {
  if (bindings.size() != holes.size())
    throw Unsupported("Unfilled mandatory hole");
  Args result;
  for (std::size_t i = 0; i < bindings.size(); ++i) {
    const auto &binding = bindings[i];
    const auto &op = binding.provider;
    if (binding.owner != task.owner)
      throw Unsupported("Sketch binding uses the wrong state owner or schema");
    if (binding.lifetime != Lifetime::invocation)
      throw Unsupported("Sketch resource must be local to one invocation");
    const auto hole = holes.at(i);
    const bool reviewed =
        std::ranges::any_of(operators, [&](const auto &known) {
          return known.role == op.role && known.operation == op.operation &&
                 known.path_policy == op.path_policy;
        });
    if (hole["count"].integer() != 1 ||
        hole["binding_kind"].text() != "native operator" ||
        hole["role"].text() != op.role || !reviewed || !supports(op, task))
      throw Unsupported("Sketch binding violates its role or effect contract");
    result.emplace_back(op.operation);
  }
  return result;
}

struct Choice {
  std::string route;
  Json plan;
};

Choice choose(const std::string &mode, const BehaviourSpec &spec,
              const Task &task, const Json &study, NativeEngine &engine,
              Budget &budget) {
  auto attempt = [&](const std::string &route, Args steps) -> Choice {
    for (auto &step : steps)
      budget.charge("expanded_step", step);
    budget.begin_construction();
    try {
      BehaviourActionProposal proposal{task.action, steps};
      auto plan = plan_behaviour(spec, "cpp", root, engine, budget.deadline, {},
                                 &proposal);
      budget.record(route, steps, "");
      return {route, plan};
    } catch (const Unsupported &error) {
      budget.record(route, steps, error.what());
      return {};
    }
  };
  if (mode == "sketch") {
    const auto holes = study["sketch"]["holes"];
    Args steps;
    try {
      steps = expand_sketch(task, holes, bind_sketch(task, holes, budget));
    } catch (const Unsupported &error) {
      budget.record("sketch", {}, error.what());
    }
    if (!steps.empty())
      if (auto result = attempt("sketch", std::move(steps));
          !result.plan.null())
        return result;
  }
  if (mode != "primitive")
    for (auto recipe : study["fixed_recipes"].items()) {
      const auto effect = required_text(recipe, "effect");
      budget.charge("recipe_match", effect);
      if (effect != task.effect ||
          recipe["destination_policy"].text() != task.path_policy ||
          recipe["native_goal"].text() != task.goal)
        continue;
      Args steps;
      for (auto step : recipe["steps"].items())
        steps.push_back(step.text());
      if (auto result = attempt("recipe", std::move(steps));
          !result.plan.null())
        return result;
    }
  if (mode != "recipe")
    return attempt("primitive", primitive_steps(task, budget));
  return {};
}

std::size_t proof_nodes(const Json &tree) {
  std::size_t total = 1;
  for (auto child : tree["args"].at(2).items())
    total += proof_nodes(child);
  return total;
}

long long elapsed(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() -
                                                               start)
      .count();
}

Json controls(const BehaviourSpec &spec, const Task &task, const Json &study,
              NativeEngine &engine, Budget &budget) {
  const auto holes = study["sketch"]["holes"];
  const auto complete = bind_sketch(task, holes, budget);
  auto verdicts = Json::object();
  auto refuse = [&](const std::string &name, std::string_view diagnostic,
                    auto attempt) {
    try {
      attempt();
    } catch (const std::runtime_error &error) {
      check(std::string_view(error.what()).starts_with(diagnostic),
            "Unexpected control diagnostic: " + std::string(error.what()));
      verdicts.set(name, Json::string(error.what()));
      return;
    }
    throw std::runtime_error("Control was incorrectly admitted: " + name);
  };
  auto binding_control = [&](const std::string &name,
                             std::string_view diagnostic, auto alter) {
    auto binding = complete;
    alter(binding);
    refuse(name, diagnostic, [&] { expand_sketch(task, holes, binding); });
  };
  binding_control("unfilled", "Unfilled mandatory hole",
                  [](auto &b) { b.pop_back(); });
  binding_control("wrong_policy", "Sketch binding violates", [&](auto &b) {
    b.at(1).provider = operators.at(task.effect == "save" ? 2 : 1);
  });
  std::string sibling;
  const auto state = spec.state();
  for (const auto &[id, field] : state.members())
    if (id != task.owner.field &&
        schema_digest(field) == task.owner.schema_sha256)
      sibling = id;
  check(!sibling.empty(), "Scope control needs a sibling with the same schema");
  binding_control("wrong_owner", "Sketch binding uses the wrong state owner",
                  [&](auto &b) { b.front().owner.field = sibling; });
  binding_control("wrong_schema", "Sketch binding uses the wrong state owner",
                  [](auto &b) { b.front().owner.schema_sha256 = "changed"; });
  binding_control("wrong_lifetime", "Sketch resource must be local",
                  [](auto &b) { b.at(1).lifetime = Lifetime::shared; });
  auto steps = expand_sketch(task, holes, complete);
  auto invalid = steps;
  std::swap(invalid.at(2), invalid.at(3));
  refuse("early_bookkeeping", "Effect proposal violates a prerequisite", [&] {
    budget.begin_construction();
    BehaviourActionProposal proposal{task.action, invalid};
    plan_behaviour(spec, "cpp", root, engine, budget.deadline, {}, &proposal);
  });
  refuse("missing_publication_provider", "Available primitive contracts", [&] {
    budget.begin_construction();
    BehaviourActionProposal proposal{task.action, steps};
    plan_behaviour(spec, "cpp", root, engine, budget.deadline,
                   {"behaviour:write_atomic_utf8"}, &proposal);
  });
  refuse("stale_operator_pin", "Frozen input digest changed",
         [&] { pinned_bytes(catalog_path, std::string(64, '0')); });
  refuse("expansion_limit", "Expansion budget exhausted", [&] {
    Budget limited{4, 1, budget.deadline};
    bind_sketch(task, holes, limited);
  });
  refuse("construction_limit", "Checked construction budget exhausted", [&] {
    Budget limited{budget.expansion_limit, 1, budget.deadline};
    limited.begin_construction();
    limited.begin_construction();
  });
  auto unbound_study = study.clone();
  auto bad_holes = Json::array();
  for (std::size_t i = 0; i + 1 < holes.size(); ++i)
    bad_holes.push(holes.at(i));
  auto bad_hole = holes.at(holes.size() - 1).clone();
  bad_hole.set("role", Json::string("unbound"));
  bad_holes.push(bad_hole);
  auto sketch = unbound_study["sketch"];
  sketch.set("holes", bad_holes);
  Budget fallback{budget.expansion_limit, budget.construction_limit,
                  budget.deadline};
  const auto selected =
      choose("sketch", spec, task, unbound_study, engine, fallback);
  check(selected.route == "recipe" && fallback.proposal_trace.size() == 2 &&
            fallback.proposal_trace.at(0)["status"].text() == "refused" &&
            fallback.expansion_trace.at(0)["kind"].text() ==
                "sketch_hole_binding",
        "Failed sketch did not charge the shared recipe fallback budget");
  refuse("fallback_expansion_limit", "Expansion budget exhausted", [&] {
    Budget limited{fallback.expansion_trace.size() - 1,
                   budget.construction_limit, budget.deadline};
    choose("sketch", spec, task, unbound_study, engine, limited);
  });
  verdicts.set("charged_recipe_fallback",
               Json::number(fallback.expansion_trace.size()));
  return verdicts;
}

int run_trial(const std::string &mode, const fs::path &goal,
              const std::string &goal_pin, const fs::path &dir) {
  const auto start = Clock::now();
  check(fs::create_directory(dir), "Use a fresh H4a output directory");
  const auto study = Json::parse(pinned_bytes(study_path, study_pin));
  const auto catalog = Json::parse(pinned_bytes(catalog_path, catalog_pin));
  verify_runtime();
  const auto input = pinned_bytes(goal, goal_pin);
  const auto spec = BehaviourSpec::from(Json::parse(input));
  const auto task = select_task(spec, catalog);
  const auto limits = study["budget"];
  Budget budget{
      static_cast<std::size_t>(limits["candidate_expansions"].integer()),
      static_cast<std::size_t>(
          limits["checked_construction_attempts"].integer()),
      start + std::chrono::milliseconds(limits["deadline_ms"].integer())};
  check(limits["build_attempts"].integer() == 1, "Unsupported build budget");
  auto report = Json::object();
  report.set("schema", Json::string("unllm.h4a-persistence-trial/1"));
  report.set("arm", Json::string(mode));
  report.set("goal_sha256", Json::string(goal_pin));
  report.set("study_sha256", Json::string(std::string(study_pin)));
  report.set("operator_catalog_sha256", Json::string(std::string(catalog_pin)));
  report.set("action", Json::string(task.action));
  report.set("owner", Json::string(task.owner.field));
  report.set("owner_schema_sha256", Json::string(task.owner.schema_sha256));
  report.set("runtime_model_calls", Json::number(0));
  report.set("build_attempts", Json::number(0));
  auto status = "failed";
  auto stage = "planning";
  try {
    NativeEngine engine(root, fs::canonical("/proc/self/exe").parent_path() /
                                  "unllm_logic_worker");
    if (mode == "controls") {
      report.set("controls", controls(spec, task, study, engine, budget));
      status = "controls_passed";
    } else {
      const auto choice = choose(mode, spec, task, study, engine, budget);
      report.set("planning_ms", Json::number(elapsed(start)));
      if (choice.plan.null())
        throw Unsupported("No candidate admitted by the arm");
      std::size_t proof = 0;
      for (auto tree : choice.plan["trees"].items())
        proof += proof_nodes(tree);
      report.set("proof_tree_nodes", Json::number(proof));
      report.set("selected_route", Json::string(choice.route));
      report.set("plan_sha256", Json::string(digest(choice.plan)));
      report.set("action_plans_sha256",
                 Json::string(digest(choice.plan["action_plans"])));
      save(dir / "plan.json", canonical(choice.plan));

      stage = "emission";
      const auto build_start = Clock::now();
      const auto job = dir / "application";
      fs::create_directory(job);
      const auto graph =
          construct_behaviour(spec, choice.plan, budget.deadline);
      save(job / "specification.json", input);
      const auto source = emit_behaviour(spec, graph, "cpp", root);
      save(job / "program.cpp", source);
      report.set("source_sha256", Json::string(sha256(source)));
      stage = "executable_validation";
      report.set("build_attempts", Json::number(1));
      const auto validation =
          validate_behaviour(spec, root, job, "cpp", budget.deadline);
      save(dir / "validation.json", canonical(validation));
      report.set("first_build_ms", Json::number(elapsed(build_start)));
      if (validation["valid"].flag()) {
        for (const auto *file : {"program", "gui_driver"})
          report.set(std::string(file) + "_sha256",
                     Json::string(sha256(read_file(job / file))));
        status = "validated";
      } else {
        report.set("diagnostic", validation["message"]);
      }
    }
  } catch (const Unsupported &error) {
    report.set("diagnostic", Json::string(error.what()));
    status = "refused";
  } catch (const ResourceLimit &error) {
    report.set("diagnostic", Json::string(error.what()));
    status = "budget_exhausted";
  } catch (const std::exception &error) {
    report.set("diagnostic", Json::string(error.what()));
  }
  report.set("status", Json::string(status));
  report.set("stage", Json::string(stage));
  report.set("charged_expansions", Json::number(budget.expansion_trace.size()));
  report.set("checked_construction_attempts",
             Json::number(budget.construction_attempts));
  report.set("expansion_trace", budget.expansion_trace);
  report.set("proposals", budget.proposal_trace);
  report.set("total_ms", Json::number(elapsed(start)));
  save(dir / "report.json", canonical(report));
  std::cout << mode << ' ' << status << '\n';
  return std::string_view(status) == "validated" ||
                 std::string_view(status) == "controls_passed"
             ? 0
             : 2;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 5)
    throw Unsupported(
        "Usage: v5-persistence-sketch-trial "
        "primitive|recipe|sketch|controls GOAL SHA256 NEW_DIRECTORY");
  const std::string mode = argv[1];
  if (mode != "primitive" && mode != "recipe" && mode != "sketch" &&
      mode != "controls")
    throw Unsupported("Unknown comparison arm");
  return run_trial(mode, argv[2], argv[3], argv[4]);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
