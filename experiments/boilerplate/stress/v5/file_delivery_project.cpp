#include "project_revision.h"

#include <iostream>

int main(int argc, char **argv) try {
  using namespace v5;
  const bool revise = argc == 7 && std::string_view(argv[1]) == "--revise";
  check(argc == 4 || revise,
        "Usage: v5-file-delivery-project DELIVERY_IMPORT SHA256 NEW_PROJECT | "
        "--revise DELIVERY_IMPORT SHA256 PROJECT EXPECTED_PARENT REQUEST_PIN");
  const int first = revise ? 2 : 1;
  const std::string descriptor_pin = argv[first + 1];
  const auto descriptor = pinned_json(argv[first], descriptor_pin);
  fields_only(descriptor, {"schema", "files", "goal_delta"});
  const bool stream = descriptor["schema"].text() == "unllm.quick-stream-delivery-import/1";
  check(stream || descriptor["schema"].text() == "unllm.file-goal-delivery-import/1",
        "Expected a verified delivery import");
  check(revise ? descriptor["goal_delta"].is_object() && descriptor["goal_delta"].size() != 0
               : !descriptor.contains("goal_delta"),
        "A revision needs a confirmed goal delta");
  const auto files = descriptor["files"];
  Args names = stream ? Args{"requirements.json", "emission.json", "project/program",
                                  "project/main.cpp", "request.txt", "delivery.json"} :
      Args{"requirements.json", "emission.json", "project/program",
                   "project/main.cpp", "project/component.hpp", "project/link-packages.json",
                   "delivery.json", "score.json"};
  if (stream && revise) names.push_back("regression.json");
  check(files.is_object() && files.size() == names.size(),
        "Delivery import must provide each original artifact");
  const auto project = fs::absolute(argv[first + 2]).lexically_normal();
  if (!revise) check(fs::create_directory(project), "Use a fresh project directory");
  const auto root = fs::canonical(project);
  ProjectRevisionStore store(root);
  const std::string parent = revise ? argv[5] : "";
  const std::string request_pin = revise ? argv[6] : "";
  check(store.current() == parent, "Project version changed before staging");
  const auto previous = revise ? store.open(parent) : Json{};
  if (revise) {
    const auto request = store.open_request(request_pin);
    check(previous["artifact_profile"].text() == (stream ? quick_stream_profile : file_delivery_profile) &&
              request["parent_revision_sha256"].text() == parent,
          "The revision request does not address this delivery");
  }
  const auto stage = root / "staged" / (revise ? "delivery-" + descriptor_pin : "delivery");
  check(fs::create_directory(stage), "Use a fresh revision stage");
  fs::create_directories(stage / "project");

  auto artifacts = Json::object();
  for (const auto &name : names) {
    const auto source = files[name];
    fields_only(source, {"path", "sha256"});
    const auto path = fs::canonical(required_text(source, "path"));
    check(fs::is_regular_file(path), "Import source is not a file: " + name);
    const auto bytes = read_file(path), pin = required_text(source, "sha256");
    check(sha256(bytes) == pin, "Import source pin differs: " + name);
    save(stage / name, bytes);
    artifacts.set(name, Json::string(pin));
  }
  fs::permissions(stage / "project/program", fs::perms::owner_read | fs::perms::owner_exec);
  auto verification = Json::object();
  verification.set("status", Json::string("passed"));
  verification.set("binary_sha256", artifacts["project/program"]);
  if (stream) {
    const auto attempt = verified_stream_attempt(Json::parse(read_file(stage / "delivery.json")));
    verification.set("cases", attempt["cases"]);
    verification.set("request_sha256", artifacts["request.txt"]);
    verification.set("delivery_sha256", artifacts["delivery.json"]);
    if (revise) {
      const auto regression = Json::parse(read_file(stage / "regression.json"));
      const auto request = store.open_request(request_pin);
      check(regression["parent_program_sha256"].text() == previous["artifacts"]["project/program"].text() &&
                regression["trial_sha256"].text() == request["trial_sha256"].text() &&
                regression["input_sha256"].text() == request["feedback"]["input_sha256"].text() &&
                artifacts["request.txt"].text() == previous["artifacts"]["request.txt"].text(),
            "The stream revision differs from the retained request or trial");
    }
  } else {
    verification.set("score_sha256", artifacts["score.json"]);
  }
  const auto verification_bytes = canonical(verification);
  save(stage / "verification.json", verification_bytes);
  artifacts.set("verification.json", Json::string(sha256(verification_bytes)));

  auto record = Json::object();
  record.set("schema", Json::string("unllm.project-revision/1"));
  record.set("artifact_profile", Json::string(stream ? quick_stream_profile : file_delivery_profile));
  const auto project_kind = stream ? ":quick-stream-delivery" : ":file-goal-delivery";
  record.set("project_sha256", revise ? previous["project_sha256"] :
                                      Json::string(sha256(descriptor_pin + project_kind)));
  record.set("parent_revision_sha256", revise ? Json::string(parent) : Json());
  record.set("artifacts", artifacts);
  if (revise) {
    record.set("goal_delta", descriptor["goal_delta"]);
    record.set("revision_request_sha256", Json::string(request_pin));
  }
  std::cout << store.publish(stage, record, parent) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
