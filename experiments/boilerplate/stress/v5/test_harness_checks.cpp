#include "transfer_support.h"
#include <cstdlib>
#include <iostream>

namespace {
using namespace v5;

void expect_case(const ProcessResult &child, const fs::path &run,
                 const std::string &id, int exit, int runner_exit,
                 const std::string &status, const std::string &failure) {
  check(child.exit_code == exit, "Incorrect harness exit: " + child.err + child.out);
  const auto receipt = Json::parse(read_file(run / "receipt.json"));
  check(canonical(Json::parse(child.out)) == canonical(receipt) &&
            receipt["schema"].text() == "unllm.test-receipt/1" &&
            receipt["registry_sha256"].text() == sha256(read_file(run / "registry.json")) &&
            receipt["exit_code"].integer() == exit && receipt["results"].size() == 1,
        "Invalid harness receipt");
  const auto row = receipt["results"].at(0);
  check(row["test"]["id"].text() == id && row["status"].text() == status &&
            row["failure_class"].text() == failure,
        "Incorrect case classification");
  if (runner_exit < 0) {
    check(row["exit_code"].null() && !row.contains("argv") && !row["artifacts"].size(),
          "An invalid input reached a child process");
    return;
  }
  check(row["exit_code"].is_integer() && row["exit_code"].integer() == runner_exit,
        "Incorrect recorded runner exit");
  for (const auto *name : {"stdout", "stderr"})
    check(row["artifacts"][name].text() == sha256(read_file(run / id / name)),
          "Stale child artifact digest");
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 7, "Usage: v5-test-harness-checks HARNESS REGISTRY RSI_REGISTRY REPLAY_REGISTRY MINER_REGISTRY RECOVERY_REGISTRY");
  const auto harness = fs::canonical(argv[1]), original = fs::canonical(argv[2]);
  const auto pin = sha256(read_file(original));
  auto pattern = (fs::canonical(fs::temp_directory_path()) / "v5-harness-check-XXXXXXXX").string();
  const auto dir = mkdtemp(pattern.data());
  check(dir != nullptr, "Cannot create harness test scratch directory");
  const fs::path work = dir;
  auto invocation = [&](const fs::path &registry, const std::string &digest,
                        const fs::path &destination, const std::string &id) {
    return Process({harness, "run", registry, digest, destination, "--test", id}).finish(after_ms(40000));
  };

  const std::string citations = "main.goal_citations", seed = "main.citation_wrong_offset";
  expect_case(invocation(original, pin, work / "positive", citations), work / "positive",
              citations, 0, 0, "pass_verified", "");
  expect_case(invocation(original, pin, work / "seeded", seed), work / "seeded",
              seed, 1, 3, "verification_failure", "oracle_mismatch");
  const auto wrong_pin = invocation(original, std::string(64, '0'), work / "untrusted", citations);
  check(wrong_pin.exit_code == 2 && !fs::exists(work / "untrusted"), "An unpinned registry ran");
  const auto overwrite = invocation(original, pin, work / "positive", citations);
  check(overwrite.exit_code == 2, "A successful receipt could be overwritten");
  const auto symbolic_base = Process({harness, "run", original, pin, work / "moving-base",
                                     "--changed-from", "HEAD"}).finish(after_ms(10000));
  check(symbolic_base.exit_code == 2 && !fs::exists(work / "moving-base"),
        "Change selection accepted a moving base");
  const auto ambiguous = Process({harness, "run", original, pin, work / "ambiguous-selection",
                                  "--test", citations, "--changed-from", std::string(40, '0')}).finish(after_ms(10000));
  check(ambiguous.exit_code == 2 && !fs::exists(work / "ambiguous-selection"),
        "Change selection combined incompatible modes");

  auto document = Json::parse(read_file(original));
  auto entry = document["tests"].at(0);
  const auto bad = work / "changed.json";
  auto altered_invocation = [&](const std::string &name) {
    const auto data = canonical(document);
    save(bad, data);
    return invocation(bad, sha256(data), work / name, citations);
  };
  entry.set("command", Json::parse(R"(["/usr/bin/false"])"));
  check(altered_invocation("arbitrary-command").exit_code == 2 && !fs::exists(work / "arbitrary-command"),
        "Registry supplied a process command");
  entry.erase("command");
  auto oracle = entry["oracle"];
  const auto original_oracle = oracle["id"].text();
  oracle.set("id", Json::string("automatically_accept"));
  check(altered_invocation("unknown-oracle").exit_code == 2 && !fs::exists(work / "unknown-oracle"),
        "Registry supplied an unknown oracle");
  oracle.set("id", Json::string(original_oracle));
  auto inputs = entry["inputs"];
  inputs.set("fixture_sha256", Json::string(std::string(64, '0')));
  expect_case(altered_invocation("stale-input"), work / "stale-input", citations, 2, -1,
              "infrastructure_error", "pinned_input_unavailable");

  const auto rsi = fs::canonical(argv[3]);
  const auto rsi_bytes = read_file(rsi);
  const std::string rsi_id = "main.causal_rsi_evidence";
  expect_case(invocation(rsi, sha256(rsi_bytes), work / "absent-rsi-corpus", rsi_id), work / "absent-rsi-corpus",
              rsi_id, 2, -1, "infrastructure_error", "pinned_rsi_evidence_unavailable");
  auto untrusted_rsi = Json::parse(rsi_bytes);
  auto rsi_inputs = untrusted_rsi["tests"].at(0)["inputs"];
  rsi_inputs.set("evaluator_workspace", Json::string("/tmp/private-evaluator"));
  const auto injected = canonical(untrusted_rsi);
  save(bad, injected);
  const auto private_request = invocation(bad, sha256(injected), work / "untrusted-rsi", rsi_id);
  check(private_request.exit_code == 2 && private_request.err.find("evaluator_workspace") != std::string::npos &&
            !fs::exists(work / "untrusted-rsi"), "RSI runner accepted an evaluator workspace");

  const auto replay = fs::canonical(argv[4]);
  const std::string replay_id = "main.causal_rsi_replay";
  const auto absent_replay = work / "absent-replay-corpus";
  expect_case(invocation(replay, sha256(read_file(replay)), absent_replay, replay_id), absent_replay, replay_id,
              2, -1, "infrastructure_error", "pinned_rsi_evidence_unavailable");
  check(!fs::exists(absent_replay / replay_id / "checkouts"), "RSI replay staged a checkout before pin validation");

  const auto miner = fs::canonical(argv[5]);
  const std::string miner_case = "main.miner_xxh32_handoff";
  const auto absent_package = work / "absent-miner-package";
  expect_case(invocation(miner, sha256(read_file(miner)), absent_package, miner_case), absent_package, miner_case,
              2, -1, "infrastructure_error", "pinned_input_unavailable");
  check(!fs::exists(absent_package / miner_case / "trial"), "Miner transfer ran without a staged package");

  auto crossed = Json::parse(read_file(fs::canonical(argv[6])));
  crossed["tests"].at(0)["inputs"]["recovered"].set("run", Json::string("v5-queue-../private"));
  const auto crossed_bytes = canonical(crossed);
  save(bad, crossed_bytes);
  const auto escaped_recovery = work / "escaped-recovery";
  const auto escape = invocation(bad, sha256(crossed_bytes), escaped_recovery, "main.miner_queue_projection_parity");
  check(escape.exit_code == 2 && escape.err.find("Invalid miner archive run name") != std::string::npos &&
            !fs::exists(escaped_recovery), "Miner recovery registry accepted a path outside the archive");

  fs::remove_all(work);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
