// Development oracle: the lookup subprocess receives examples only. Expected
// identities and fresh transfer outputs are available exclusively to this
// verifier.
#include "generated_sequence.h"
#include "sequence_domain.h"
#include "transfer_support.h"
#include <iostream>
#include <map>
#include <set>
using namespace v5;
namespace {
Json example(const Json &input, const Json &output) {
  auto e = Json::object();
  e.set("input", input);
  e.set("output", output);
  return e;
}
Json list(std::initializer_list<Json> values) {
  auto a = Json::array();
  for (const auto &v : values)
    a.push(v);
  return a;
}
} // namespace
int main(int argc, char **argv) try {
  if (argc > 1 && std::string_view(argv[1]) == "--generated")
    return verify_generated_sequence(argc, argv);
  check(argc == 7, "Usage: v5-sequence-verify PACKAGE PACKAGE_SHA SQLITE "
                   "SQLITE_SHA CASES NEW_DIRECTORY");
  const auto pkg = fs::canonical(argv[1]), bundle = pkg / "bundle",
             db = fs::canonical(argv[3]);
  const auto bin = fs::canonical("/proc/self/exe").parent_path(),
             run_dir = fs::absolute(argv[6]);
  check(fs::create_directory(run_dir), "Use a fresh verification directory");
  verify_bundle(pkg, argv[2]);
  const auto fixture = Json::parse(read_file(argv[5]));
  const auto input = fixture["query_input"], fresh = fixture["transfer_input"];
  auto controls = Json::object(), passes = Json::array(),
       programs = Json::array();
  const auto catalog =
      Json::parse(read_file(bundle / "providers/contracts.json"));
  size_t count = 0;
  for (const auto &p : catalog["providers"].items())
    if (sequence_candidate(p))
      ++count;
  check(count == fixture["cases"].size() && count > 1,
        "Port-only baseline or fixture population changed");
  auto lookup = [&](const std::string &label, const Json &examples,
                    const fs::path &index, const std::string &pin) {
    const auto path = run_dir / label;
    check(fs::create_directory(path), "Duplicate verifier case");
    auto request = Json::object();
    request.set("examples", examples);
    save(path / "request.json", canonical(request));
    const auto output = path / "build";
    auto call = Process({bin / "v5-sequence-build", pkg, argv[2], index, pin,
                         path / "request.json", output})
                    .finish(after_ms(60000));
    check(call.exit_code == 0 || call.exit_code == 2,
          "Build failed: " + call.err);
    auto answer = Json::parse(read_file(output / "decision.json"));
    bool selected = answer["status"].text() == "selected";
    check((call.exit_code == 0) == selected &&
              fs::exists(output / "program") == selected,
          "Unexpected program delivery");
    return answer;
  };
  std::set<std::string> verified;
  for (const auto &row : fixture["cases"].items()) {
    const auto label = std::to_string(passes.size());
    auto answer = lookup(label, list({example(input, row.at(1))}), db, argv[4]);
    check(answer["status"].text() == "selected" &&
              answer["matched"].size() == 1,
          "No unique selection on " + label);
    auto id = answer["matched"].at(0).text();
    check(id == row.at(0).text() && verified.insert(id).second,
          "Wrong or duplicate selection on " + label);
    auto dir = run_dir / label / "build";
    const auto actual = decode(execute(dir / "program", dir, encode(fresh)));
    check(canonical(actual) == canonical(row.at(2)),
          "Fresh transfer failed for " + id);
    programs.push(actual);
    passes.push(Json::string(id));
  }
  // Substitute each other emitted provider's actual transfer output for the
  // intended one.
  int killed = 0;
  for (size_t i = 0; i < programs.size(); ++i)
    for (size_t j = 0; j < programs.size(); ++j)
      if (i != j &&
          canonical(programs.at(j)) != canonical(fixture["cases"].at(i).at(2)))
        ++killed;
  check(size_t(killed) == count * (count - 1),
        "Fresh oracle missed a provider substitution");
  auto control = [&](const std::string &name, const Json &ex,
                     const char *status, size_t m, size_t u, size_t c) {
    const auto a = lookup(name, ex, db, argv[4]);
    check(a["status"].text() == status && a["matched"].size() == m &&
              a["unknown"].size() == u && a["contradicted"].size() == c,
          "Unexpected evidence classification on " + name);
    controls.set(name, a);
  };
  const auto empty = Json::array(),
             singleton = list({Json::string("new unseen input")});
  const auto expected = fixture["cases"].at(0).at(1);
  control("collision", list({example(empty, empty)}), "ambiguous", count, 0, 0);
  control("unseen", list({example(fresh, fresh)}), "insufficient_evidence", 0,
          count, 0);
  control("mixed", list({example(input, expected), example(fresh, fresh)}),
          "insufficient_evidence", 0, 1, count - 1);
  control("contradicted", list({example(input, singleton)}),
          "no_observed_match", 0, 0, count);
  control("inconsistent",
          list({example(input, expected), example(input, singleton)}),
          "inconsistent_examples", 0, 0, 0);
  control("unsupported",
          list({example(list({Json::string("two\nlines")}), empty)}),
          "unsupported_domain", 0, 0, 0);
  control("joint", list({example(input, expected), example(empty, empty)}),
          "selected", 1, 0, count - 1);
  // A missing observation for another provider must prevent unique selection.
  fs::copy_file(db, run_dir / "masked.sqlite");
  run({"sqlite3", "-bail", "masked.sqlite",
       "DELETE FROM observation WHERE id='reverse_order'"},
      run_dir);
  auto masked = lookup("missing_known_rival", list({example(input, expected)}),
                       run_dir / "masked.sqlite",
                       sha256(read_file(run_dir / "masked.sqlite")));
  check(masked["status"].text() == "insufficient_evidence" &&
            masked["matched"].size() == 1 && masked["unknown"].size() == 1 &&
            masked["contradicted"].size() == count - 2,
        "Missing rival was excluded");
  controls.set("missing_known_rival", masked);
  auto summary = Json::object();
  summary.set("port_only_candidates_per_case", Json::number(count));
  summary.set("fresh_transfers_passed", passes);
  summary.set("wrong_provider_substitutions_rejected", Json::number(killed));
  summary.set("controls", controls);
  summary.set("query_projection", Json::string(argv[4]));
  summary.set("package", Json::string(argv[2]));
  summary.set("fixture_digest", Json::string(digest(fixture)));
  save(run_dir / "summary.json", canonical(summary));
  std::cout << passes.size() << " fresh transfers passed; " << killed
            << " wrong-provider substitutions rejected; " << controls.size()
            << " evidence controls passed\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
