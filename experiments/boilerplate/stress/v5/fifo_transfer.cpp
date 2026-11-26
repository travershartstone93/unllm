// Verify the ordinary artifact emitter against an independent two-receiver
// client.
#include "transfer_support.h"
#include <iostream>
using namespace v5;
int main(int argc, char **argv) try {
  check(argc == 6, "Usage: v5-fifo-transfer PACKAGE PIN FIXTURE NEW_DIRECTORY "
                   "ELIGIBLE_CLASS_IDS_JSON|projected");
  const auto pkg = fs::canonical(argv[1]), bundle = pkg / "bundle",
             bin = fs::canonical("/proc/self/exe").parent_path();
  verify_bundle(pkg, argv[2]);
  const auto fixture = Json::parse(read_file(argv[3]));
  const auto dir = fs::absolute(argv[4]);
  check(fs::create_directory(dir), "Use a fresh transfer directory");
  const auto client = fs::path(UNLLM_SOURCE_DIR) /
                      "experiments/boilerplate/stress/v5/fifo_client.cpp";
  save(dir / "spec.json", canonical(fixture["spec"]));
  const bool projected = std::string(argv[5]) == "projected";
  const auto ids = projected
                       ? Json::parse(run({bin / "v5-class-lookup", pkg, argv[2],
                                          dir / "spec.json", "state_protocol"}))
                       : Json::parse(read_file(argv[5]));
  save(dir / "eligible.json", canonical(ids));
  if (projected && ids.size() > 1) {
    std::cout << "Multiple eligible classes; no unique binding\n";
    return 2;
  }
  // Deliberately prefer the real implementation even in the empty-eligibility
  // arm.
  save(dir / "picks.json", R"([{"id":"u84"}])");
  auto emission = Process({bin / "brick-header-emit", bundle, dir / "spec.json",
                           dir / "picks.json", dir / "eligible.json"})
                      .finish(after_ms(5000));
  save(dir / "emitter.stderr", emission.err);
  if (emission.exit_code) {
    check(emission.err.find("No registered class implements") !=
              std::string::npos,
          "Unexpected emitter failure: " + emission.err);
    std::cout << "No eligible class implements the requested methods\n";
    return 2;
  }
  const auto plan = Json::parse(emission.out);
  check(plan["brick"].text() == "u84" &&
            plan["filename"].text() == "work_queue.hpp" &&
            plan["uncovered"].is_array() && !plan["uncovered"].size(),
        "Unexpected header binding");
  save(dir / "emission.json", canonical(plan));
  save(dir / "work_queue.hpp", required_text(plan, "source"));
  run({"c++", "-std=c++17", "-I", dir, client, "-o", dir / "program"});
  std::string commands, expected;
  for (const auto &step : fixture["steps"].items()) {
    commands += step.at(0).text() + " " + step.at(1).text() + " " +
                std::to_string(step.at(2).integer()) + "\n";
    expected += step.at(3).text() + "\n";
  }
  check(!expected.empty(), "Empty trace");
  save(dir / "expected", expected);
  for (auto name : {"first", "repeat"}) {
    const auto probe = dir / name;
    fs::create_directory(probe);
    check(execute(dir / "program", probe, commands) == expected,
          "Public queue trace differs from expected observations");
  }
  auto receipt = Json::object();
  receipt.set("fixture", Json::string(digest(fixture)));
  receipt.set("package", Json::string(argv[2]));
  receipt.set("public_header",
              Json::string(sha256(read_file(dir / "work_queue.hpp"))));
  receipt.set("program", Json::string(sha256(read_file(dir / "program"))));
  receipt.set("client", Json::string(sha256(read_file(client))));
  receipt.set("steps", Json::number(fixture["steps"].size()));
  receipt.set("observed_sha256", Json::string(sha256(expected)));
  receipt.set("eligible", ids);
  save(dir / "summary.json", canonical(receipt));
  std::cout << fixture["steps"].size() << " observations matched twice\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
