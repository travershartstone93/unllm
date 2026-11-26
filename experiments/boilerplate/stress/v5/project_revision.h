#pragma once
#include "object_job.h"

namespace v5 {
class ProjectRevisionStore {
public:
  explicit ProjectRevisionStore(const fs::path &directory) : root(directory) {
    fs::create_directories(root / "revisions");
    fs::create_directories(root / "staged");
  }

  fs::path directory(const std::string &id) const {
    check(id.size() == 64 &&
              id.find_first_not_of("0123456789abcdef") == std::string::npos,
          "Invalid project revision identifier");
    return root / "revisions" / id;
  }

  std::string current() const {
    if (!fs::exists(root / "current.json"))
      return {};
    const auto pointer = Json::parse(read_file(root / "current.json"));
    check(pointer["schema"].text() == "unllm.project-current/1",
          "Incompatible project pointer");
    return required_text(pointer, "revision_sha256");
  }

  Json open(const std::string &id) const {
    const auto dir = directory(id);
    const auto record = pinned_json(dir / "revision.json", id);
    verify(dir, record);
    return record;
  }

  std::string publish(const fs::path &stage, const Json &record,
                      const std::string &expected) {
    JobLock lock(root);
    require_current(expected);
    check(record["parent_revision_sha256"].text() == expected &&
              stage.parent_path() == root / "staged" && fs::is_directory(stage),
          "Staged revision has incompatible provenance");
    if (!expected.empty())
      check(open(expected)["project_sha256"].text() ==
                record["project_sha256"].text(),
            "Staged revision belongs to a different project");
    verify(stage, record);
    const auto bytes = canonical(record), id = sha256(bytes);
    const auto final = directory(id);
    if (fs::exists(final)) {
      // A verified generation may survive a stop before the pointer changes.
      open(id);
    } else {
      save(stage / "revision.json", bytes);
      flush_job_path(stage / "revision.json");
      std::set<fs::path> directories;
      for (const auto &[name, pin] : record["artifacts"].members()) {
        const auto path = stage / name;
        flush_job_path(path);
        for (auto parent = path.parent_path(); parent != stage;
             parent = parent.parent_path())
          directories.insert(parent);
      }
      for (auto it = directories.rbegin(); it != directories.rend(); ++it)
        flush_job_path(*it, true);
      flush_job_path(stage, true);
      fs::rename(stage, final);
      flush_job_path(final.parent_path(), true);
      flush_job_path(stage.parent_path(), true);
    }
    select(id);
    return id;
  }

  std::string rollback(const std::string &expected) {
    JobLock lock(root);
    require_current(expected);
    const auto record = open(expected);
    const auto parent = required_text(record, "parent_revision_sha256");
    check(open(parent)["project_sha256"].text() ==
              record["project_sha256"].text(),
          "Rollback parent belongs to a different project");
    select(parent);
    return parent;
  }

private:
  fs::path root;

  void require_current(const std::string &expected) const {
    check(current() == expected,
          "Current revision differs from the expected parent");
  }

  void select(const std::string &id) {
    auto pointer = Json::object();
    pointer.set("schema", Json::string("unllm.project-current/1"));
    pointer.set("revision_sha256", Json::string(id));
    const auto stage = root / "current.pending";
    save(stage, canonical(pointer));
    flush_job_path(stage);
    fs::rename(stage, root / "current.json");
    flush_job_path(root, true);
  }

  static void verify(const fs::path &dir, const Json &record) {
    check(record["schema"].text() == "unllm.project-revision/1",
          "Incompatible project revision");
    const auto artifacts = record["artifacts"];
    for (const std::string name :
         {"requirements.json", "emission.json", "project/materialization.json",
          "project/source-map.json", "project/objects.json", "project/program",
          "verification.json"})
      check(artifacts[name].is_string(), "Missing revision artifact: " + name);
    for (const auto &[name, pin] : artifacts.members()) {
      const fs::path relative(name);
      check(!relative.is_absolute() &&
                relative.lexically_normal() == relative && !relative.empty() &&
                *relative.begin() != "..",
            "Invalid revision artifact path");
      const auto path = dir / relative;
      check(fs::is_regular_file(path), "Missing revision artifact: " + name);
      check(fs::canonical(path) == dir / relative &&
                sha256(read_file(path)) == pin.text(),
            "Revision artifact changed: " + name);
    }
    const auto verification = Json::parse(read_file(dir / "verification.json"));
    check(verification["status"].text() == "passed" &&
              verification["binary_sha256"].text() ==
                  artifacts["project/program"].text(),
          "Revision is not independently verified");
  }
};
} // namespace v5
