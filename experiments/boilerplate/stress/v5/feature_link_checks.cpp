#include "package_record.h"
#include "transfer_support.h"
#include <iostream>
#include <set>

using namespace v5;
namespace {
struct Pilot {
  fs::path package, tool, registry, overlay, draft, other, work;
  std::string generation, pin;
  Json observations = Json::object();

  Json observe(const std::string &name, Args command) {
    auto result = Json::parse(run(command, work));
    save(work / (name + ".json"), canonical(result));
    observations.set(name, result["status"]);
    return result;
  }
  fs::path input(const std::string &name, const Json &value) const {
    auto file = work / (name + ".input.json");
    save(file, canonical(value));
    return file;
  }
  Json discovery(const std::string &name, const fs::path &source,
                 const std::string &query, const fs::path &links,
                 const std::string &digest, const fs::path &questions) {
    auto selection = Json::object();
    selection.set("query", Json::string(query));
    Args call{tool, "--discover", package, generation, questions, source,
              input(name, selection)};
    if (!links.empty()) call.insert(call.end(), {links, digest});
    return observe(name, call);
  }
};

Json provider_links(const Json &report) {
  auto links = Json::object();
  for (const auto &card : report["categories"].items())
    for (const auto &member : card["members"].items())
      for (const auto &provider : member["providers"].items()) {
        auto id = required_text(provider, "provider_id");
        auto link = provider["feature_link"];
        if (links.contains(id))
          check(canonical(links[id]) == canonical(link), "Inconsistent cross-category link");
        links.set(id, link);
      }
  return links;
}
} // namespace

int main(int argc, char **argv) try {
  check(argc == 11, "Usage: v5-feature-link-checks PACKAGE PIN DRAFT_BIN "
                     "QUESTIONS LINKS LINK_PIN PREFIX_DRAFT OTHER_DRAFT H3_FIXTURE NEW_DIR");
  Pilot p{fs::canonical(argv[1]), fs::canonical(argv[3]), fs::canonical(argv[4]),
          fs::canonical(argv[5]), fs::canonical(argv[7]), fs::canonical(argv[8]),
          fs::absolute(argv[10]), argv[2], argv[6]};
  check(fs::create_directory(p.work), "Use a new evidence directory");
  const auto original = pinned_json(p.overlay, p.pin);
  const auto fixtures = Json::parse(read_file(argv[9]));
  const auto direct = p.observe("direct", {p.tool, "--guide", p.registry, p.draft});
  const auto other = p.observe("other-direct", {p.tool, "--guide", p.registry, p.other});
  check(direct["status"].text() == "question" && other["status"].text() == "question",
        "Both drafts must already have a question");
  const auto baseline = p.discovery("unmapped-generation", p.draft, "literal prefix",
                                    {}, {}, p.registry);
  const auto reviewed = p.discovery("reviewed", p.draft, "literal prefix",
                                    p.overlay, p.pin, p.registry);
  auto linked = provider_links(reviewed);
  check(reviewed["catalog_question_links"].text() == "reviewed" &&
            reviewed["application_feasibility"].text() == "unassessed" &&
            linked.size() == 1 && linked["x16"]["status"].text() == "reviewed" &&
            linked["x16"]["draft_question_matches"].flag() &&
            linked["x16"]["descriptor_sha256"].text() == direct["question"]["descriptor_sha256"].text() &&
            canonical(linked["x16"]["path"]) == R"(["parameters","prefix"])" &&
            baseline["catalog_question_links"].text() == "unassessed" &&
            canonical(reviewed["guidance"]) == canonical(direct) &&
            canonical(baseline["guidance"]) == canonical(direct),
        "Reviewed feature must describe the exact existing question");
  const auto overview = p.discovery("overview", p.draft, "", p.overlay, p.pin, p.registry);
  const auto all = provider_links(overview);
  check(all.size() == 13, "Incomplete provider view");
  for (const auto &[id, link] : all.members())
    check(link["status"].text() == (id == "x16" ? "reviewed" : "unassessed"),
          "Unexpected feature assessment: " + id);
  const auto unrelated = p.discovery("other-draft", p.other, "literal prefix",
                                     p.overlay, p.pin, p.registry);
  check(canonical(unrelated["guidance"]) == canonical(other) &&
            !provider_links(unrelated)["x16"]["draft_question_matches"].flag(),
        "A catalog link cannot select a question for a different draft");
  const auto repeated = p.discovery("repeat", p.draft, "literal prefix",
                                     p.overlay, p.pin, p.registry);
  check(canonical(repeated) == canonical(reviewed), "Repeat changed discovery bytes");

  const auto quarantine = [&](const std::string &name, const fs::path &links,
                              const std::string &pin, const fs::path &registry) {
    const auto report = p.discovery(name, p.draft, "literal prefix", links, pin, registry);
    check(report["status"].text() == "listed" &&
              report["catalog_question_links"].text() == "quarantined" &&
              provider_links(report)["x16"]["status"].text() == "unassessed" &&
              canonical(report["guidance"]) == canonical(direct),
          "Invalid link metadata changed ordinary browsing or guidance");
  };
  quarantine("wrong-sidecar-pin", p.overlay, std::string(64, '0'), p.registry);
  auto changed_registry = p.work / "changed-registry.input.json";
  save(changed_registry, read_file(p.registry) + "\n");
  quarantine("registry-changed", p.overlay, p.pin, changed_registry);
  auto mutation = [&](const std::string &name, Json value) {
    auto path = p.input(name, value);
    quarantine(name, path, sha256(read_file(path)), p.registry);
  };
  for (const auto *field : {"contract_digest", "descriptor_sha256", "parameter_type"}) {
    auto doc = original.clone();
    doc["links"].at(0).set(field, Json::string("substitution"));
    mutation(field, doc);
  }
  auto wrong_stage = original.clone();
  wrong_stage.set("generation_sha256", Json::string(std::string(64, '0')));
  mutation("wrong-generation", wrong_stage);
  auto wrong_question = original.clone();
  wrong_question["links"].at(0).set("question_id", other["question"]["descriptor"]["id"]);
  wrong_question["links"].at(0).set("descriptor_sha256", other["question"]["descriptor_sha256"]);
  mutation("wrong-question-scope", wrong_question);
  auto wrong_evidence = original.clone();
  wrong_evidence["links"].at(0)["evidence"].set("independent", Json::string("evidence/standalone.json#item_count"));
  mutation("wrong-evidence", wrong_evidence);

  const auto answer = [&](const std::string &name, const Json &value) {
    auto answer = Json::object();
    answer.set("question_sha256", reviewed["guidance"]["question_sha256"]);
    answer.set("action", Json::string("answer"));
    answer.set("value", value);
    return p.observe(name, {p.tool, "--guide", p.registry, p.draft, p.input(name, answer)});
  };
  for (const auto &name : {"empty", "literal", "whitespace"}) {
    auto value = std::string(name) == "whitespace" ? Json::string("  Café / ") : fixtures["valid"][name]["prefix"];
    check(value.is_string(), "Missing frozen literal");
    auto answered = answer(std::string("answered-") + name, value);
    const auto revised = answered["review"]["draft"];
    check(answered["status"].text() == "answered" &&
              revised["native_goal"]["parameters"]["prefix"].is_string() &&
              revised["native_goal"]["parameters"]["prefix"].text() == value.text() &&
              revised["request"].text() == direct["review"]["draft"]["request"].text() &&
              revised["decisions"].at(1)["origin"]["descriptor_sha256"].text() ==
                  linked["x16"]["descriptor_sha256"].text(),
          "Literal was altered between question and typed goal");
    auto approval = Json::object();
    approval.set("review_sha256", answered["review_sha256"]);
    approval.set("approve", Json::boolean(true));
    auto result = p.observe(std::string("blocked-") + name, {p.tool, p.input("revised", revised),
                                                             p.input("approval", approval)});
    check(result["status"].text() == "blocked" && !result.contains("frozen_goal"),
          "An advisory link admitted an unsupported native goal");
  }
  for (const auto &[id, value] : Json::parse(R"({"integer":7,"null":null})").members())
    check(answer(std::string("reject-") + id, value)["status"].text() == "invalid_answer",
          "Wrong type reached the literal goal");
  check(answer("reject-oversized", Json::string(std::string(513, 'a')))["status"].text() == "invalid_answer",
        "Oversized literal reached the typed goal");

  auto receipt = Json::object();
  receipt.set("schema", Json::string("unllm.feature-link-development/1"));
  receipt.set("generation_sha256", Json::string(p.generation));
  receipt.set("feature_links_sha256", Json::string(p.pin));
  receipt.set("observations", p.observations);
  save(p.work / "receipt.json", canonical(receipt));
  std::cout << canonical(receipt) << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
