#include "file_intent_clarification.h"
#include "goal_citation_validation.h"
#include "job_files.h"
#include "qualified_binding_view.h"
#include "reviewed_conditional_records.h"

#include <iostream>

using namespace v5;

namespace {
using binding_admission::file_pin;
using binding_admission::object;

struct Pin {
  fs::path path;
  std::string sha256;
};

Pin reference(const Json &parent, const char *key, bool optional = false) {
  if (optional && !parent.contains(key)) return {};
  const auto ref = parent[key];
  fields_only(ref, {"path", "sha256"});
  return {fs::canonical(required_text(ref, "path")), required_text(ref, "sha256")};
}

struct Context {
  Pin catalog, receipt, endpoints, conditional;
};

void verify_current_import(const Context &context, const Json &manifest, const Json &receipt) {
  const binding_admission::Package package{context.catalog.path, manifest};
  const auto view = manifest["interfaces"]["current_contract_import"];
  constexpr auto record_path = "evidence/current-contract-import/receipt.json";
  constexpr auto parent_path = "evidence/current-contract-import/parent-manifest.json";
  constexpr auto registry_path = "evidence/current-contract-import/registry.json";
  check(view["version"].text() == "unllm.current-contract-import/1" &&
            view["record"].text() == record_path &&
            receipt["status"].text() == "verified" &&
            receipt["record_sha256"].text() == package.pin(record_path) &&
            receipt["semantic_ports_sha256"].text() == package.pin("semantic-ports.json"),
        "Current import receipt differs from the catalog");
  const auto record = package.json(record_path), scope = record["requested_scope"];
  const auto authority = record["authority"], binding = record["binding"], key = binding["key"];
  const auto request = required_text(record, "request_sha256");
  check(record["schema"].text() == view["version"].text() &&
            scope["schema"].text() == "unllm.current-contract-import-scope/1" &&
            scope["permission"].text() == "isolated_exact_binding_import" &&
            scope["parent_sha256"].text() == view["parent_sha256"].text() &&
            scope["parent_sha256"].text() == package.pin(parent_path) &&
            request == digest(scope) && view["request_sha256"].text() == request &&
            receipt["request_sha256"].text() == request && authority["status"].text() == "approved" &&
            authority["registry_section"].text() == "reviewed_import_batches" &&
            record["registry"].text() == registry_path &&
            authority["registry"]["sha256"].text() == package.pin(registry_path) &&
            receipt["members"].size() == 1 && canonical(binding) == canonical(receipt["members"].at(0)) &&
            canonical(binding) == canonical(scope["binding"]),
        "Current import does not carry the authorized binding scope");
  (void)package.json(parent_path);
  const auto registry = package.json(registry_path);
  const auto batches = authority["matched_batches"];
  check(batches.is_array() && batches.size() == 1, "Expected one exact import authority");
  const auto entry = binding_admission::exact_row(registry["reviewed_import_batches"][batches.at(0).text()],
                                                    "binding_id", required_text(key, "binding_id"));
  check(entry["current_contract_import"]["decision"].text() == "approved" &&
            entry["current_contract_import"]["request_sha256"].text() == request,
        "Scope is absent from the approved import registry");
  PinnedDatabase db(package.root / "contracts.sqlite", package.pin("contracts.sqlite"));
  const auto rows = package.json("bundle/providers/contracts.json")["providers"];
  const auto selected = binding_admission::QualifiedBindingView(package).select(
      db.get(), rows, required_text(key, "binding_id"), required_text(key, "from"),
      required_text(key, "to"), {"postconditions"});
  check(canonical(selected["record"]) == canonical(binding), "Receipt member is absent from exact lookup");
}

Context verify_context(const Pin &input) {
  const auto profile = pinned_json(input.path, input.sha256);
  fields_only(profile, {"schema", "catalog", "receipt", "endpoints", "conditional_return"});
  check(profile["schema"].text() == "unllm.native-file-request-context/1",
        "Unsupported native file-request context");
  Context result{reference(profile, "catalog"), reference(profile, "receipt"),
                 reference(profile, "endpoints", true), reference(profile, "conditional_return", true)};
  const auto manifest = pinned_json(result.catalog.path / "manifest.json", result.catalog.sha256);
  const auto receipt = pinned_json(result.receipt.path, result.receipt.sha256);
  check(manifest["schema"].text() == "unllm.staged-acquisition/1" &&
            manifest["contract_version"].text() == "unllm.brick-contract/1" &&
            manifest["status"].text() == "local additive staged review" &&
            receipt["manifest_sha256"].text() == result.catalog.sha256 &&
            canonical(receipt["production_activation"]) == "false",
        "Receipt does not authorize this isolated catalog");
  if (!result.endpoints.path.empty())
    (void)pinned_json(result.endpoints.path, result.endpoints.sha256);
  const auto view = manifest["interfaces"]["conditional_bindings"];
  if (receipt["schema"].text() == "unllm.current-contract-import-result/1") {
    check(result.conditional.path.empty() && !result.endpoints.path.empty() &&
              (view.null() || view["ordinary_lookup"].text() == "excluded"),
          "Current import context requires ordinary bindings and reviewed endpoints");
    verify_current_import(result, manifest, receipt);
  } else if (receipt["schema"].text() == "unllm.reviewed-local-batch/1") {
    const auto batch = manifest["interfaces"]["reviewed_local_batch"];
    check(view.null() && batch["version"].text() == "unllm.reviewed-local-batch/1" &&
              required_text(receipt, "parent_sha256") == batch["parent_sha256"].text() &&
              required_text(receipt, "selection_sha256") == batch["selection_sha256"].text() &&
              required_text(receipt, "qualification_sha256") == batch["qualification_sha256"].text(),
          "Legacy receipt differs from its reviewed catalog interface");
  } else {
    check(receipt["schema"].text() == "unllm.conditional-family-return-receipt/1" &&
              !result.conditional.path.empty() && !result.endpoints.path.empty() && !view.null(),
          "Conditional catalog requires its authenticated return and reviewed endpoints");
  }
  if (!result.conditional.path.empty()) {
    const auto authority = conditional_return_authority(result.conditional.path, result.conditional.sha256);
    const auto handoff = authority["handoff"], verified_receipt = authority["receipt"];
    const auto lineage = verified_receipt["lineage"];
    check(!result.endpoints.path.empty(), "Conditional return requires reviewed file endpoints");
    if (view.null()) {
      check(lineage["predecessor_manifest_sha256"].text() == result.catalog.sha256 &&
                lineage["predecessor_receipt_sha256"].text() == result.receipt.sha256,
            "Conditional return belongs to a different predecessor");
    } else {
      check(canonical(view) == canonical(lineage) && canonical(receipt) == canonical(verified_receipt) &&
                handoff["package"].text() == result.catalog.path.string() &&
                handoff["receipt"].text() == result.receipt.path.string() &&
                handoff["receipt_sha256"].text() == result.receipt.sha256 &&
                handoff["manifest_sha256"].text() == result.catalog.sha256,
            "Conditional handoff belongs to a different catalog or receipt");
      (void)conditional_member_bytes({result.catalog.path, manifest}, "conditional-bindings.json",
                                    required_text(handoff, "conditional_bindings_sha256"));
    }
  }
  return result;
}

void save_state(const fs::path &session, const Json &state) {
  const auto pending = session / "state.pending";
  save(pending, canonical(state));
  flush_job_path(pending);
  fs::rename(pending, session / "state.json");
  flush_job_path(session, true);
}

Json current_reply(const Json &state) {
  auto reply = state["intake"].clone();
  if (reply.contains("ticket_sha256")) {
    const auto ticket = object({{"native_ticket_sha256", reply["ticket_sha256"]},
                                {"session_identity", state["identity"]}});
    reply.set("ticket_sha256", Json::string(digest(ticket)));
  }
  reply.set("session_identity", state["identity"]);
  if (state.contains("delivery")) reply.set("delivery", state["delivery"]);
  return reply;
}

void construct(const fs::path &session, const Context &context, const fs::path &builder, Json state) {
  const auto goal = state["intake"]["decision"]["frozen_goal"];
  check(goal.is_object(), "Shared approval did not export a file goal");
  const auto goal_path = session / "approved-goal.json";
  const auto job = session / "build";
  const auto bytes = canonical(goal);
  save(goal_path, bytes);
  flush_job_path(goal_path);
  check(!fs::exists(job), "File session already has a build job");

  auto outcome = object({{"status", Json::string("building")},
                         {"goal_sha256", Json::string(sha256(bytes))},
                         {"catalog_sha256", Json::string(context.catalog.sha256)}});
  state.set("delivery", outcome);
  save_state(session, state);

  Args command{builder, "build", context.catalog.path, context.catalog.sha256, goal_path, job};
  if (!context.endpoints.path.empty())
    command.insert(command.end(), {"--reviewed-endpoints", context.endpoints.path, context.endpoints.sha256});
  if (!context.conditional.path.empty())
    command.insert(command.end(), {"--reviewed-conditional", context.conditional.path, context.conditional.sha256});
  try {
    const auto result = Process(command, session, 256 * 1024).finish(after_ms(30000));
    save(session / "build.stdout", result.out);
    save(session / "build.stderr", result.err);
    outcome.set("exit", Json::number(result.exit_code));
    if (fs::is_regular_file(job / "decision.json"))
      outcome.set("decision_sha256", Json::string(file_pin(job / "decision.json")));
    if (fs::is_regular_file(job / "gap.json"))
      outcome.set("gap_sha256", Json::string(file_pin(job / "gap.json")));
    const auto program = job / "program";
    if (result.exit_code == 0 && fs::is_regular_file(program)) {
      outcome.set("status", Json::string("built"));
      outcome.set("program", Json::string(program.string()));
      outcome.set("program_sha256", Json::string(file_pin(program)));
    } else {
      outcome.set("status", Json::string("build_stopped"));
    }
  } catch (const std::exception &error) {
    outcome.set("status", Json::string("build_stopped"));
    outcome.set("diagnostic", Json::string(error.what()));
  }
  state.set("delivery", outcome);
  save_state(session, state);
}

Json session_turn(int argc, char **argv) {
  check(argc == 5 || argc == 7 || argc == 8,
        "Usage: v5-file-request CONTEXT SHA REQUEST SESSION [--approve TICKET | --skip TICKET | --answer TICKET JSON]");
  const Pin profile{fs::canonical(argv[1]), argv[2]};
  const auto context = verify_context(profile);
  const auto request = read_file(fs::canonical(argv[3]), unllm::native::experiment::goal_request_byte_limit);
  const auto session = fs::absolute(argv[4]).lexically_normal();
  const auto self = fs::canonical("/proc/self/exe");
  const auto builder = self.parent_path() / "v5-semantic-build";
  const auto registry = fs::path(UNLLM_SOURCE_DIR) /
      "experiments/boilerplate/stress/v5/file_goal_questions.json";
  const auto identity = object({
      {"profile_sha256", Json::string(profile.sha256)}, {"catalog_sha256", Json::string(context.catalog.sha256)},
      {"request_sha256", Json::string(sha256(request))}, {"registry_sha256", Json::string(file_pin(registry))},
      {"session", Json::string(session.string())}, {"intake_sha256", Json::string(file_pin(self))},
      {"builder_sha256", Json::string(file_pin(builder))}, {"compiler_sha256", Json::string(file_pin("/usr/bin/c++"))}});
  const bool fresh = argc == 5 && fs::create_directory(session);
  check(fs::canonical(session) == session && fs::is_directory(session), "Expected an isolated session directory");
  const JobLock lock(session);
  auto state = Json::object(), submissions = Json::array();
  if (fresh) {
    save(session / "request.txt", request);
    flush_job_path(session / "request.txt");
    state.set("identity", identity);
  } else {
    state = Json::parse(read_file(session / "state.json", 1024 * 1024));
    check(canonical(state["identity"]) == canonical(identity) &&
              read_file(session / "request.txt", unllm::native::experiment::goal_request_byte_limit) == request,
          "Session request, catalog context or toolchain changed");
    submissions = state["submissions"];
    if (argc == 5) return current_reply(state);
    check(!state.contains("delivery") && state["intake"]["status"].text() == "clarify" &&
              current_reply(state)["ticket_sha256"].text() == argv[6],
          "Approval or answer belongs to a different or completed review");
    const auto action = std::string_view(argv[5]);
    check((argc == 8 && action == "--answer") ||
              (argc == 7 && (action == "--approve" || action == "--skip")),
          "Use a displayed answer, Skip or explicit approval");
    auto entry = object({{"ticket_sha256", state["intake"]["ticket_sha256"]},
                         {"action", Json::string(std::string(action.substr(2)))}});
    if (action == "--approve") entry.set("approve", Json::boolean(true));
    if (action == "--answer") entry.set("value", Json::parse(argv[7]));
    submissions.push(entry);
  }

  const auto submitted = session / "proposed-submissions.json";
  save(submitted, canonical(submissions));
  const auto reply = unllm::native::experiment::clarify_file_request(
      registry, session / "request.txt", submitted, false);
  state.set("submissions", submissions);
  state.set("intake", reply);
  if (reply["status"].text() == "approved") construct(session, context, builder, state);
  else save_state(session, state);
  return current_reply(state);
}
} // namespace

int main(int argc, char **argv) try {
  std::cout << canonical(session_turn(argc, argv)) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
