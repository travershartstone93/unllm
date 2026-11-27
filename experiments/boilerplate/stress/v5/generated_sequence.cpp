#include "generated_sequence.h"
#include "package_record.h"
#include "sequence_domain.h"
#include "transfer_support.h"
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <random>

namespace v5 {
namespace {
using Records = std::vector<std::string>;

Json rows(const Records &records) {
  auto result = Json::array();
  for (const auto &record : records) result.push(Json::string(record));
  return result;
}

// Reference definition by input position. The emitted provider maintains a
// set of seen values. The oracle reads only the input and the file result.
Json first_occurrences(const Records &records, const Json &observed) {
  auto expected = Json::array();
  for (auto it = records.begin(); it != records.end(); ++it)
    if (std::find(records.begin(), it, *it) == it) expected.push(Json::string(*it));
  auto result = Json::object();
  result.set("expected", expected);
  result.set("matched", Json::boolean(canonical(expected) == canonical(observed)));
  return result;
}

Json sorted_records(const Records &records, const Json &observed) {
  std::map<std::string, std::size_t> input_counts, output_counts;
  for (const auto &record : records) ++input_counts[record];
  Records output;
  for (const auto &record : observed.items()) {
    output.push_back(record.text());
    ++output_counts[output.back()];
  }
  // The file codec admits printable ASCII only. String ordering in that
  // domain is ascending byte order. A histogram also preserves multiplicity.
  const bool order = std::is_sorted(output.begin(), output.end());
  const bool multiplicity = input_counts == output_counts;
  auto expected = Json::array();
  for (const auto &[record, count] : input_counts)
    for (std::size_t i = 0; i < count; ++i) expected.push(Json::string(record));
  auto result = Json::object();
  result.set("expected", expected);
  result.set("order_matches", Json::boolean(order));
  result.set("multiplicity_matches", Json::boolean(multiplicity));
  result.set("matched", Json::boolean(order && multiplicity));
  return result;
}

struct Oracle {
  const char *id, *binding;
  Json (*evaluate)(const Records &, const Json &);
};

constexpr Oracle first_oracle{"first-occurrence/1", "unique_lines", first_occurrences};
constexpr Oracle sort_oracle{"ascending-bytewise-multiset/1", "sort_lines", sorted_records};

struct Mutation {
  const char *id;
  std::string_view anchor, replacement;
};

constexpr Mutation adjacent{"consecutive_duplicates_only", "bricks::unique(", "bricks::consecutive("};
constexpr Mutation descending{"descending_order", "bricks::sorted(",
    "[](const auto& records) { return bricks::reversed(bricks::sorted(records)); }("};
constexpr Mutation drop_duplicates{"drop_duplicates", "bricks::sorted(",
    "[](const auto& records) { return bricks::consecutive(bricks::sorted(records)); }("};

std::vector<Records> generate(std::uint32_t seed, std::size_t count) {
  std::vector<Records> cases{
      {}, {""}, {std::string(256, 'z')}, {"same", "same"},
      {" ", " a ", "A", "a", "p/x.txt", "!"}, Records(64, "same")};
  constexpr std::array<std::string_view, 8> vocabulary{
      "", " ", "alpha", "Alpha", " beta ", "p/x.txt", "a", "_"};
  // The standard engine defines its exact output sequence. Mapping draws
  // directly by modulus also fixes the distribution across standard libraries.
  std::mt19937 engine(seed);
  for (std::size_t i = 0; i < count; ++i) {
    Records input;
    const auto length = 1 + engine() % 64;
    for (std::size_t j = 0; j < length; ++j)
      input.emplace_back(vocabulary[engine() % vocabulary.size()]);
    cases.push_back(std::move(input));
  }
  return cases;
}

Json qualified_binding(const fs::path &package, const Json &manifest, std::string_view operation) {
  const auto files = manifest["files"];
  const auto contracts = pinned_json(package / "contracts.json", required_text(files, "contracts.json"));
  const auto catalog = pinned_json(package / "bundle/providers/contracts.json",
                                   required_text(files, "bundle/providers/contracts.json"));
  Json binding;
  for (const auto &entry : catalog["providers"].items()) {
    if (entry["id"].text() != operation) continue;
    check(binding.null() && sequence_candidate(entry) && entry["effect"].text() == operation,
          "Ambiguous or incompatible sequence binding");
    binding = entry;
  }
  check(!binding.null(), "Missing sequence binding");
  Json selected;
  for (const auto &contract : contracts.items()) {
    if (contract["capability_id"].text() != operation) continue;
    const auto interface = contract["interface"], source = contract["source"];
    const auto header = "headers/" + required_text(binding, "header");
    check(selected.null() && contract["provider_id"].text() == binding["brick"].text() &&
              contract["qualification"]["level"].text() == "ordinary-emission-tested" &&
              interface["callable"].text() == binding["call"].text() &&
              interface["structural_input"].text() == binding["from"].text() &&
              interface["structural_output"].text() == binding["to"].text() &&
              contract["claims"]["postconditions"]["status"].text() == "observed" &&
              source["header"].text() == header &&
              source["implementation_sha256"].text() == required_text(files, "bundle/" + header),
          "Sequence contract differs from the pinned callable");
    selected = contract;
  }
  check(!selected.null(), "Sequence contract is unqualified");
  return binding;
}

Json mutate(const Json &plan, const Mutation &mutation) {
  auto source = required_text(plan, "source");
  const auto offset = source.find(mutation.anchor);
  check(offset != source.npos && source.find(mutation.anchor, offset + mutation.anchor.size()) == source.npos,
        "Expected exactly one mutation anchor in emitted sequence source");
  source.replace(offset, mutation.anchor.size(), mutation.replacement);
  auto result = plan.clone();
  result.set("source", Json::string(source));
  return result;
}

Json check_case(const fs::path &dir, const fs::path &program, const Records &input, const Oracle &oracle) {
  check(fs::create_directory(dir), "Duplicate sequence probe directory");
  const auto input_rows = rows(input);
  const auto output = decode(execute(program, dir, encode(input_rows), after_ms(5000), false));
  auto verdict = oracle.evaluate(input, output);
  verdict.set("input", input_rows);
  verdict.set("observed", output);
  return verdict;
}

Json minimize(const fs::path &work, const fs::path &mutant, Records input, const Oracle &oracle) {
  check(fs::create_directory(work), "Duplicate counterexample directory");
  std::size_t attempt = 0;
  for (std::size_t index = 0; index < input.size();) {
    auto smaller = input;
    smaller.erase(smaller.begin() + index);
    if (!check_case(work / std::to_string(attempt++), mutant, smaller, oracle)["matched"].flag()) {
      input = std::move(smaller);
      index = 0;
    } else {
      ++index;
    }
  }
  auto witness = check_case(work / "minimal", mutant, input, oracle);
  check(!witness["matched"].flag(), "Minimization lost the counterexample");
  witness.set("deletion_attempts", Json::number(attempt));
  return witness;
}
} // namespace

int verify_generated_sequence(int argc, char **argv) {
  check(argc == 7, "Usage: v5-sequence-verify --generated PACKAGE PACKAGE_SHA FIXTURE FIXTURE_SHA NEW_DIRECTORY");
  // The generated mode has a separate verifier-owned input contract.
  const auto fixture = pinned_json(argv[4], argv[5]);
  fields_only(fixture, {"schema", "family", "generator", "oracle", "seed", "count", "mutation"});
  check(fixture["schema"].text() == "unllm.sequence-generation/1" &&
            fixture["family"].text() == family && fixture["generator"].text() == "bounded-ascii-duplicates/1",
        "Unknown sequence generator or family");
  const auto oracle_name = required_text(fixture, "oracle");
  check(oracle_name == first_oracle.id || oracle_name == sort_oracle.id, "Unknown sequence oracle");
  const auto &oracle = oracle_name == sort_oracle.id ? sort_oracle : first_oracle;
  const Mutation *mutation = nullptr;
  if (oracle_name == first_oracle.id && !fixture.contains("mutation")) mutation = &adjacent;
  if (oracle_name == sort_oracle.id) {
    const auto name = required_text(fixture, "mutation");
    if (name == descending.id) mutation = &descending;
    if (name == drop_duplicates.id) mutation = &drop_duplicates;
  }
  check(mutation != nullptr, "Unsupported mutation for the selected sequence oracle");
  const auto seed = fixture["seed"], count = fixture["count"];
  check(seed.is_integer() && seed.integer() >= 0 && seed.integer() <= UINT32_MAX &&
            count.is_integer() && count.integer() >= 1 && count.integer() <= 64,
        "Sequence seed or count outside the generator domain");
  const auto package = fs::canonical(argv[2]), bundle = package / "bundle";
  const auto manifest = pinned_json(package / "manifest.json", argv[3]);
  verify_bundle(package, argv[3]);
  const auto binding = qualified_binding(package, manifest, oracle.binding);
  const auto cases = generate(static_cast<std::uint32_t>(seed.integer()), count.integer());
  const auto bin = fs::canonical("/proc/self/exe").parent_path(), work = fs::absolute(argv[6]);
  check(fs::create_directory(work) && fs::create_directory(work / "reference") &&
            fs::create_directory(work / "mutant"), "Use a fresh verification directory");

  auto inputs = Json::array();
  for (const auto &input : cases) inputs.push(rows(input));
  const auto input_bytes = canonical(inputs);
  save(work / "inputs.json", input_bytes);
  auto candidates = Json::array();
  candidates.push(binding);
  const auto emitted = emit(bundle, bin, work / "reference", "text/plain", "text/plain",
                            oracle.binding, Json::object(), candidates)["providers"];
  check(emitted.size() == 1 && emitted.at(0)["status"].text() == "complete", "Sequence plan incomplete");
  const auto plan = emitted.at(0);
  compile(bundle, work / "reference", plan);
  compile(bundle, work / "mutant", mutate(plan, *mutation));

  auto results = Json::array();
  std::size_t passed = 0, killed = 0;
  std::optional<std::size_t> first;
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const auto label = std::to_string(i);
    const auto valid = check_case(work / "reference" / label, work / "reference/program", cases[i], oracle);
    const auto mutant = check_case(work / "mutant" / label, work / "mutant/program", cases[i], oracle);
    passed += valid["matched"].flag();
    if (!mutant["matched"].flag()) {
      ++killed;
      if (!first) first = i;
    }
    auto case_pair = Json::object();
    case_pair.set("reference", valid);
    case_pair.set("mutant", mutant);
    results.push(case_pair);
  }

  auto receipt = Json::object(), binaries = Json::object();
  for (const std::string arm : {"reference", "mutant"})
    binaries.set(arm, Json::string(sha256(read_file(work / arm / "program"))));
  receipt.set("schema", Json::string("unllm.sequence-generation-receipt/1"));
  receipt.set("catalog_sha256", Json::string(argv[3]));
  receipt.set("fixture_sha256", Json::string(argv[5]));
  receipt.set("configuration", fixture);
  receipt.set("registered_binding_sha256", Json::string(digest(binding)));
  receipt.set("inputs_sha256", Json::string(sha256(input_bytes)));
  receipt.set("binaries", binaries);
  receipt.set("mutant", Json::string(mutation->id));
  receipt.set("reference_passed", Json::number(passed));
  receipt.set("mutant_mismatches", Json::number(killed));
  receipt.set("checks", results);
  if (first) {
    receipt.set("first_counterexample_index", Json::number(*first));
    receipt.set("minimal_counterexample", minimize(work / "shrink", work / "mutant/program", cases[*first], oracle));
  }
  save(work / "receipt.json", canonical(receipt));
  return passed == cases.size() && killed ? 0 : 3;
}
} // namespace v5
