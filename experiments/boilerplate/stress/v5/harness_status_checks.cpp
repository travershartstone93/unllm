#include "transfer_support.h"
#include <cstdlib>
#include <iostream>

namespace {
using namespace v5;

Json find_id(const Json &rows, const std::string &id) {
  for (const auto &row : rows.items())
    if (row["id"].text() == id) return row;
  throw std::runtime_error("Missing reported ID " + id);
}

Json report(const ProcessResult &result, int exit) {
  check(result.exit_code == exit, "Unexpected audit exit: " + result.err);
  const auto document = Json::parse(result.out);
  check(document["schema"].text() == "unllm.v5-acceptance-status/1" &&
            document["exit_code"].integer() == exit, "Invalid acceptance status envelope");
  return document;
}

void expect_issue(const Json &document, const std::string &state,
                  const std::string &recorded_activation) {
  const auto receipt = find_id(document["evidence"], "active")["verification"];
  const auto criteria = find_id(document["gates"], "H1b")["criteria"];
  const auto accounting = find_id(criteria, "H1b.accounting");
  check(receipt["status"].text() == state && accounting["recorded_state"].text() == "satisfied" &&
            accounting["effective_state"].text() == state &&
            find_id(accounting["evidence_issues"], "active")["next"].is_string() &&
            find_id(criteria, "H1b.activation")["recorded_state"].text() == recorded_activation,
        "Audit lost a recorded assessment or accepted mismatched evidence");
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 3, "Usage: v5-acceptance-status-checks HARNESS MAP");
  const auto harness = fs::canonical(argv[1]), map_path = fs::canonical(argv[2]);
  auto pattern = (fs::temp_directory_path() / "v5-acceptance-status-check-XXXXXXXX").string();
  const auto directory = mkdtemp(pattern.data());
  check(directory != nullptr, "Cannot create acceptance status test directory");
  const fs::path work = directory;
  const auto corpus = work / "corpus", fixture = work / "map.json";
  const auto invoke = [&](const Args &args) {
    Args command{harness, "status", "--plan", "V5"};
    command.insert(command.end(), args.begin(), args.end());
    return Process(command).finish(after_ms(5000));
  };

  const auto h5 = report(invoke({"--gate", "H5"}), 0);
  check(h5["map_sha256"].text() == sha256(read_file(map_path)) && h5["gates"].size() == 1 &&
            find_id(h5["gates"].at(0)["criteria"], "H5.maintenance")["effective_state"].text() == "failed",
        "Scoped audit did not preserve the original maintenance result");
  auto map = Json::parse(read_file(map_path));
  const auto activation = find_id(find_id(map["gates"], "H1b")["criteria"], "H1b.activation");
  const auto recorded_activation = required_text(activation, "state");
  expect_issue(report(invoke({"--gate", "H1b"}), 2), "unavailable", recorded_activation);

  auto active = find_id(map["evidence"], "active");
  const auto receipt_path = corpus / active["path"].text();
  const std::string receipt = "Synthetic frozen corpus receipt\n";
  active.set("sha256", Json::string(sha256(receipt)));
  fs::create_directories(receipt_path.parent_path());
  save(receipt_path, receipt);
  const auto pin_map = [&] {
    const auto bytes = canonical(map);
    save(fixture, bytes);
    return sha256(bytes);
  };
  const auto pin = pin_map();
  const Args arguments{"--gate", "H1b", "--map", fixture, pin, "--corpus", corpus};
  const auto matched = invoke(arguments);
  const auto positive = report(matched, 0);
  check(invoke(arguments).out == matched.out &&
            find_id(positive["gates"].at(0)["criteria"], "H1b.accounting")["effective_state"].text() == "satisfied",
        "Verified audit did not reproduce");

  save(receipt_path, "Changed receipt\n");
  const auto changed = report(invoke(arguments), 1);
  expect_issue(changed, "stale", recorded_activation);
  check(find_id(changed["evidence"], "active")["verification"]["observed_sha256"].text() == sha256(read_file(receipt_path)),
        "Stale evidence did not report the observed hash");
  auto markdown_arguments = arguments;
  markdown_arguments.insert(markdown_arguments.end(), {"--format", "markdown"});
  const auto markdown = invoke(markdown_arguments);
  check(markdown.exit_code == 1 && markdown.out.starts_with("# V5 acceptance status") &&
            markdown.out.find("Recorded assessment **satisfied**") != std::string::npos,
        "Markdown hides stale evidence or its recorded assessment");
  fs::remove(receipt_path);
  expect_issue(report(invoke(arguments), 2), "unavailable", recorded_activation);

  const auto outside = work / "outside.txt";
  save(outside, receipt);
  fs::create_symlink(outside, receipt_path);
  const auto escaped = invoke(arguments);
  check(escaped.exit_code == 2 && escaped.out.empty() && escaped.err.find("outside its root") != escaped.err.npos,
        "An out-of-root symlink was accepted");
  check(invoke({"--map", fixture, std::string(64, '0')}).exit_code == 2, "Alternate map accepted a wrong pin");

  map["plan"].set("sha256", Json::string(std::string(64, '0')));
  const auto old_plan = report(invoke({"--map", fixture, pin_map(), "--gate", "H2"}), 1);
  check(old_plan["plan"]["verification"]["status"].text() == "stale" &&
            find_id(old_plan["gates"].at(0)["criteria"], "H2.composition")["effective_state"].text() == "stale",
        "A changed plan left an assessment current");
  active.set("path", Json::string("../outside.txt"));
  check(invoke({"--map", fixture, pin_map(), "--gate", "H2"}).exit_code == 2,
        "A scoped audit accepted an invalid map path");
  active.set("path", Json::string(receipt_path.lexically_relative(corpus).string()));
  active.set("id", Json::string("renamed-active"));
  check(invoke({"--map", fixture, pin_map(), "--gate", "H2"}).exit_code == 2,
        "A scoped audit accepted a dangling evidence reference");
  fs::remove_all(work);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
