#pragma once

#include "catalog_snapshot.h"
#include "boxed_formula_build.h"
#include "record_file_goal.h"
#include "package_record.h"
#include "reviewed_archive_intake.h"
#include "reviewed_record_intake.h"
#include "reviewed_scalar_file.h"
#include "frame_inventory_support.h"
#include "reviewed_frame_intake.h"
#include <cstdlib>
#include <iostream>
#include <optional>

namespace v5 {
inline fs::path installed_catalog_directory() {
  const char *configured = std::getenv("CORPUS_ROOT");
  const fs::path root = configured && *configured ? configured : "/run/media/whisper/UNLLM_CORPUS/unllm";
  return root / "boilerplate";
}

inline fs::path installed_file_profile(const unllm::native::ReviewedCatalogSnapshot &catalog) {
  return installed_catalog_directory() / "file-build" / catalog.manifest_sha256 / "profile.json";
}

inline int build_installed_file(const std::string &task_bytes, const fs::path &resources,
                               const unllm::native::ReviewedCatalogSnapshot &catalog,
                               const Json &intake = {}) {
  const auto task = Json::parse(task_bytes);
  if (task["version"].text() == boxed_goal_version)
    validate_boxed_goal(task);
  else {
    check(frame_inventory_task(task) ||
              task["version"].text() == "unllm.semantic-task/1",
          "Unsupported reviewed file specification");
    if (frame_inventory_task(task))
      validate_frame_inventory(task);
    else if (task.contains("file_report"))
      validate_scalar_file(task);
    else
      (void)validate_bounded_file_task(task);
  }

  const auto profile_path = installed_file_profile(catalog);
  check(fs::is_regular_file(fs::symlink_status(profile_path)),
        "Reviewed file construction is unavailable for active catalog " + catalog.manifest_sha256);
  const auto profile = fs::canonical(profile_path);
  const auto profile_bytes = read_file(profile, 64 * 1024);
  const auto settings = Json::parse(profile_bytes);
  check(settings["schema"].text() == "unllm.file-build-profile/1" &&
            settings["catalog_sha256"].text() == catalog.manifest_sha256,
        "File-build profile belongs to a different catalog");
  const auto compiler = settings["compiler"];
  fields_only(compiler, {"path", "sha256"});
  const auto cxx = fs::canonical(required_text(compiler, "path"));
  check(cxx.parent_path() == "/usr/bin" && sha256(read_file(cxx)) == compiler["sha256"].text(),
        "File-build compiler differs from its pin");

  const auto artifact_root = fs::absolute(".artifacts");
  fs::create_directories(artifact_root);
  auto pattern = (fs::canonical(artifact_root) / "job-XXXXXX").string();
  check(::mkdtemp(pattern.data()) != nullptr, "Cannot allocate a private file build job");
  const fs::path work(pattern), job = work / "build";
  const auto saved = work / "specification.json";
  save(saved, task_bytes);
  const auto tool = fs::canonical("/proc/self/exe"), bin = tool.parent_path();
  const auto data = fs::canonical(resources);
  Args command{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
               "--ro-bind", "/usr", "/usr", "--ro-bind", "/etc", "/etc",
               "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
               "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
               "--ro-bind", cxx.string(), "/usr/bin/c++"};
  for (const auto &path : {bin, data, catalog.package, profile.parent_path()})
    command.insert(command.end(), {"--ro-bind", path.string(), path.string()});
  if (fs::exists(data / ".deps")) {
    const auto deps = fs::canonical(data / ".deps");
    if (deps != data / ".deps")
      command.insert(command.end(), {"--ro-bind", deps.string(), deps.string()});
  }
  const auto libraries = bin.parent_path() / "lib";
  if (fs::is_directory(libraries))
    command.insert(command.end(), {"--ro-bind", libraries.string(), libraries.string()});
  command.insert(command.end(), {"--bind", work.string(), work.string(), "--chdir", work.string(),
      "--setenv", "PATH", "/usr/bin", "--setenv", "LANG", "C.UTF-8", "--setenv", "HOME", "/tmp",
      "--setenv", "UNLLM_MODEL", "off", "--setenv", "UNLLM_NO_SERVER", "1",
      "--setenv", "UNLLM_FILE_BUILD_RESOURCES", data.string(), "--",
      "/usr/bin/prlimit", "--core=0", "--cpu=60:60", "--as=1073741824:1073741824",
      "--fsize=8388608:8388608", "--", tool.string(), "build", catalog.package.string(),
      catalog.manifest_sha256, saved.string(), job.string(), "--reviewed-endpoints",
      profile.string(), sha256(profile_bytes)});

  auto report = Json::object();
  report.set("schema", Json::string("unllm.installed-file-build/1"));
  report.set("catalog_sha256", Json::string(catalog.manifest_sha256));
  report.set("profile_sha256", Json::string(sha256(profile_bytes)));
  report.set("specification_sha256", Json::string(sha256(task_bytes)));
  if (!intake.null()) {
    const auto review_path = work / "request-review.json";
    save(review_path, canonical(intake));
    report.set("intake", Json::string(review_path.string()));
    report.set("intake_sha256", Json::string(sha256(canonical(intake))));
  }
  report.set("job", Json::string(job.string()));
  ProcessResult execution{1, {}, {}};
  try {
    execution = Process(command, work.string(), 1024 * 1024).finish(after_ms(120000));
  } catch (const std::exception &error) {
    execution.err = error.what();
  }
  save(work / "stdout", execution.out);
  save(work / "stderr", execution.err);
  report.set("exit", Json::number(execution.exit_code));
  const auto decision = job / "decision.json";
  if (fs::is_regular_file(decision)) report.set("decision", Json::string(decision.string()));
  const auto program = job / "program";
  const auto frame_runtime = job / "runtime/libzstd.so.1";
  if (execution.exit_code == 0) {
    check(fs::is_regular_file(program), "File builder returned no executable");
    report.set("program", Json::string(program.string()));
    report.set("program_sha256", Json::string(sha256(read_file(program))));
    report.set("arguments", Json::parse(R"(["INPUT","OUTPUT"])"));
    if (frame_inventory_task(task)) {
      check(fs::is_regular_file(frame_runtime), "Frame build returned no pinned runtime");
      report.set("runtime", binding_admission::object({{"path", Json::string(frame_runtime.string())},
          {"sha256", Json::string(binding_admission::file_pin(frame_runtime))}}));
    }
  } else {
    const auto gap = job / "gap.json";
    if (fs::is_regular_file(gap)) report.set("gap", Json::string(gap.string()));
    if (!execution.err.empty()) report.set("diagnostic", Json::string(execution.err));
  }
  save(work / "report.json", canonical(report));
  std::cout << canonical(report) << '\n';
  return execution.exit_code;
}

inline int installed_file_build(const fs::path &specification, const fs::path &resources) {
  const auto task_bytes = read_file(specification, 64 * 1024);
  const auto catalog = capture_reviewed_catalog(installed_catalog_directory() / "active",
                                                ReviewedCatalogUse::file_construction);
  return build_installed_file(task_bytes, resources, catalog);
}

inline void attach_ascii_review_choices(RecordIntake &intake, const AsciiClassifierCatalog &catalog) {
  using binding_admission::object;
  std::map<std::string, std::vector<Json>> categories;
  for (const auto &classifier : catalog.classifiers) {
    const auto proof = classifier.selection["evidence"];
    categories[required_text(proof, "meaning")].push_back(proof);
  }
  const auto open = intake.review["open_classifier_choices"].items();
  auto questions = Json::array();
  for (auto question : intake.questions.items()) {
    const auto key = question["field"].text();
    if (std::ranges::any_of(open, [&](const Json &field) { return field.text() == key; })) {
      auto choices = Json::array();
      for (const auto &[meaning, rows] : categories) if (rows.size() == 1) {
        const auto &row = rows.front();
        choices.push(object({{"label", Json::string(meaning)}, {"description", row["description"]},
            {"answer", Json::string(key + "=" + meaning)}, {"contract_sha256", row["binding"]["contract_sha256"]},
            {"scope_sha256", row["scope_sha256"]}}));
      }
      if (choices.size() == 0)
        question.set("question", Json::string(question["question"].text() +
            " The active catalog has no unique reviewed choices."));
      question.set("choices", choices);
    }
    questions.push(question);
  }
  intake.questions = questions;
  auto confirmed = Json::array();
  std::size_t unverified = 0;
  for (const auto &answer : saved_report_answers(intake.review).items()) {
    const auto text = answer.text();
    const auto equals = text.find('=');
    check(equals != text.npos, "Malformed classifier answer");
    const auto category = categories.find(text.substr(equals + 1));
    if (category == categories.end() || category->second.size() != 1) {
      ++unverified;
      continue;
    }
    const auto &proof = category->second.front();
    confirmed.push(object({{"answer", answer}, {"description", proof["description"]},
        {"contract_sha256", proof["binding"]["contract_sha256"]}, {"scope_sha256", proof["scope_sha256"]}}));
  }
  if (unverified) {
    intake.task = {};
    intake.questions.push(object({{"field", Json::string("answer")},
        {"question", Json::string("Choose a single verified classification from the active catalog.")}}));
  }
  intake.review.set("confirmed_classifier_choices", confirmed);
}

inline bool offered_classifier_answer(const RecordIntake &intake, const std::string &answer) {
  for (const auto &question : intake.questions.items())
    for (const auto &choice : question["choices"].items())
      if (choice["answer"].text() == answer) return true;
  return false;
}

inline int review_installed_file(const std::string &request, bool archive, bool json,
                                 const fs::path &resources, const std::string &answer,
                                 std::optional<RecordIntake> prepared = {},
                                 std::optional<unllm::native::ReviewedCatalogSnapshot> captured = {},
                                 bool guided = false) {
  RecordIntake intake;
  unllm::native::ReviewedCatalogSnapshot catalog;
  bool registered = false;
  try {
    catalog = captured ? *captured : capture_reviewed_catalog(installed_catalog_directory() / "active",
                                                               ReviewedCatalogUse::file_construction);
    registered = fs::is_regular_file(fs::symlink_status(installed_file_profile(catalog)));
    if (prepared) {
      intake = std::move(*prepared);
    } else if (guided) {
      check(answer.empty(), "Open the Guided review before applying an answer");
      intake = ground_guided_file(request, Json::array());
    } else if (archive) {
      intake = ground_archive_record_intake(request, answer);
    } else if (frame_inventory_request(request)) {
      intake = ground_frame_inventory(request, answer);
    } else if (scalar_file_request(request)) {
      const bool ascii = ascii_file_request(request);
      intake = ground_scalar_file(request, ascii ? std::string{} : answer);
      if (ascii && (intake.review["open_classifier_choices"].size() || !answer.empty())) {
        const binding_admission::Package pkg{catalog.package, pinned_json(catalog.package / "manifest.json", catalog.manifest_sha256)};
        const auto classifiers = scan_ascii_classifiers(pkg, catalog.manifest_sha256);
        attach_ascii_review_choices(intake, classifiers);
        if (!answer.empty()) {
          check(offered_classifier_answer(intake, answer), "The classifier answer is not an offered choice for this field.");
          intake = ground_scalar_file(request, answer);
          attach_ascii_review_choices(intake, classifiers);
        }
      }
      if (answer.empty() && intake.task.null() && guided_file_candidate(request)) {
        auto review = ground_guided_file(request, Json::array());
        const auto offered = [](const Json &question) { return question["choices"].size() != 0; };
        const auto quick_answer = [&](const Json &question) {
          return offered(question) || question["question"].text().find("--file-answer") != std::string::npos;
        };
        if (std::ranges::any_of(review.questions.items(), offered) ||
            !std::ranges::any_of(intake.questions.items(), quick_answer))
          intake = std::move(review);
      }
    } else if (guided_file_candidate(request) && answer.empty()) {
      intake = ground_guided_file(request, Json::array());
    } else {
      intake = ground_record_intake(request, answer, {catalog.package,
          pinned_json(catalog.package / "manifest.json", catalog.manifest_sha256)});
    }
    if (has_unmapped_guided_source(intake))
      intake = ground_editable_file(request, intake.review["guided_actions"], Json::array());
  } catch (const std::exception &error) {
    intake.task = {};
    intake.review.set("catalog_diagnostic", Json::string(error.what()));
  }
  auto &reply = intake.review;
  reply.set("schema", Json::string("unllm.installed-file-review/1"));
  reply.set("request", Json::string(request));
  reply.set("request_sha256", Json::string(sha256(request)));
  if (!catalog.manifest_sha256.empty())
    reply.set("catalog_sha256", Json::string(catalog.manifest_sha256));
  reply.set("profile_available", Json::boolean(registered));
  reply.set("questions", intake.questions);
  if (!intake.task.null() && registered) {
    reply.set("status", Json::string("grounded"));
    return build_installed_file(canonical(intake.task), resources, catalog, reply);
  }
  reply.set("status", Json::string("clarify"));
  if (!registered && !reply.contains("catalog_diagnostic"))
    reply.set("catalog_diagnostic", Json::string("The active generation has no installed file-build profile."));
  if (json) std::cout << canonical(reply) << '\n';
  else {
    std::set<std::string> shown;
    for (const auto &review : reply["source_reviews"].items()) {
      const auto id = review["source_id"].text();
      if (shown.insert(id).second) {
        std::cout << id << "  " << reply["source_clauses"][id]["quote"].text() << '\n';
        if (review.contains("confirm"))
          std::cout << "  To confirm this source: --file-answer '" << review["confirm"].text() << "'\n";
      }
      std::cout << "  " << review["summary"].text() << '\n';
    }
    for (const auto &edit : reply["source_edits"].items())
      std::cout << "  " << edit["fragment"].text() << "  " << edit["kind"].text() << ": "
                << edit["original"]["quote"].text() << " => " << edit["value"].text() << '\n';
    for (const auto &item : intake.questions.items()) {
      std::cout << item["question"].text() << '\n';
      if (reply.contains("review_mode") && item["evidence"]["quote"].is_string())
        std::cout << "  " << item["evidence"]["quote"].text() << '\n';
      for (const auto &choice : item["choices"].items())
        std::cout << "  " << choice["label"].text() << " — " << choice["description"].text()
                  << " (--file-answer '" << choice["answer"].text() << "')\n";
    }
    if (reply.contains("catalog_diagnostic")) std::cout << reply["catalog_diagnostic"].text() << '\n';
  }
  return 2;
}

inline int reopen_installed_file_review(const fs::path &path, bool json, const fs::path &resources,
                                       const std::string &answer) try {
  const auto saved = Json::parse(read_file(path, 128 * 1024));
  check(saved["schema"].text() == "unllm.installed-file-review/1" && saved["status"].text() == "clarify",
        "Expected a saved clarification review");
  const auto request = required_text(saved, "request");
  const auto mode = saved["review_mode"].text();
  const bool editable = mode == "guided-file-report/2";
  const bool guided = mode == "guided-file-report/1" || editable;
  check(request.find('\0') == request.npos && sha256(request) == saved["request_sha256"].text() &&
        (guided || scalar_file_request(request)), "Saved request identity or review kind differs");
  if (guided) {
    auto catalog = capture_reviewed_catalog(installed_catalog_directory() / "active", ReviewedCatalogUse::file_construction);
    check(saved["catalog_sha256"].text() == catalog.manifest_sha256,
          "Saved Guided review belongs to a different catalog generation");
    auto actions = saved["guided_actions"].clone();
    auto editor = editable ? saved["editor_actions"].clone() : Json::array();
    auto verified = editable ? ground_editable_file(request, actions, editor) : ground_guided_file(request, actions);
    for (const auto &[key, value] : verified.review.members())
      check(canonical(saved[key]) == canonical(value), "Saved Guided interpretation differs from the original evidence");
    check(verified.task.null() && canonical(saved["questions"]) == canonical(verified.questions),
          "Saved Guided questions differ from the original evidence");
    if (editable || has_unmapped_guided_source(verified)) {
      if (guided_editor_action(answer)) {
        editor.push(Json::string(answer));
        // An edit can shift field ordinals and changes the interpretation
        // being reviewed, so previous confirmations must be renewed.
        actions = Json::array();
      } else if (!answer.empty()) {
        actions.push(Json::string(answer));
      }
      verified = ground_editable_file(request, actions, editor);
    } else if (!answer.empty()) {
      check(!guided_editor_action(answer), "Open a source edit on an unresolved fragment first");
      actions.push(Json::string(answer));
      verified = ground_guided_file(request, actions);
    }
    return review_installed_file(request, false, json, resources, {}, std::move(verified), std::move(catalog));
  }
  auto answers = saved_report_answers(saved);
  auto verified = ground_scalar_file_answers(request, answers);
  std::optional<unllm::native::ReviewedCatalogSnapshot> captured;
  std::optional<AsciiClassifierCatalog> classifiers;
  if (ascii_file_request(request)) {
    captured = capture_reviewed_catalog(installed_catalog_directory() / "active", ReviewedCatalogUse::file_construction);
    check(saved["catalog_sha256"].text() == captured->manifest_sha256,
          "Saved classifier review belongs to a different catalog generation");
    const binding_admission::Package pkg{captured->package,
        pinned_json(captured->package / "manifest.json", captured->manifest_sha256)};
    classifiers = scan_ascii_classifiers(pkg, captured->manifest_sha256);
    attach_ascii_review_choices(verified, *classifiers);
  }
  for (auto key : {"source_clauses", "grounded_fields", "operation_mentions", "field_citations", "context",
                   "answer", "answers", "open_classifier_choices", "confirmed_classifier_choices"})
    check(canonical(verified.review[key]) == canonical(saved[key]), "Saved report facts or answers differ");
  check(verified.task.null() && canonical(verified.questions) == canonical(saved["questions"]),
        "Saved report questions differ");
  if (!answer.empty()) {
    check(answers.size() < 8 && answer.size() <= 256, "Too many report answers or answer too long");
    check(!classifiers || offered_classifier_answer(verified, answer),
          "The classifier answer is not an offered choice for this field.");
    answers.push(Json::string(answer));
    verified = ground_scalar_file_answers(request, answers);
    if (classifiers) attach_ascii_review_choices(verified, *classifiers);
    check(canonical(saved_report_answers(verified.review)) == canonical(answers),
          "Answer does not resolve an open typed field. Reopen the prior review and try again.");
  }
  return review_installed_file(request, false, json, resources, {}, std::move(verified), std::move(captured));
} catch (const std::exception &error) {
  if (json) {
    std::cout << canonical(binding_admission::object({
        {"schema", Json::string("unllm.installed-file-review/1")}, {"status", Json::string("review_refused")},
        {"diagnostic", Json::string(error.what())}})) << '\n';
  } else {
    std::cerr << error.what() << '\n';
  }
  return 2;
}
} // namespace v5
