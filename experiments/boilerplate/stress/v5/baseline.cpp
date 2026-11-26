// H0 comparison of the existing indexed-search, vocabulary and inference paths.
#include "unllm/symbolic/process.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <unicode/unistr.h>

using namespace unllm::native;
namespace fs = std::filesystem;
using Command = std::vector<std::string>;

namespace {
std::string run(const Command &command, const fs::path &cwd = {}) {
  auto result = Process(command, cwd).finish(after_ms(60000));
  if (result.exit_code != 0)
    throw std::runtime_error(command.front() + " failed: " + result.err);
  return result.out;
}

void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}

std::vector<std::string> split(const std::string &text, char delimiter) {
  std::istringstream input(text);
  std::vector<std::string> fields;
  for (std::string field; std::getline(input, field, delimiter);)
    fields.push_back(field);
  return fields;
}

Json strings(const std::vector<std::string> &list) {
  Json result = Json::array();
  for (const auto &item : list)
    result.push(Json::string(item));
  return result;
}

template <class Normalize>
Json sample(const Command &command, Normalize normalize) {
  Json result = Json::object(), durations = Json::array(), reference;
  std::vector<double> elapsed;
  for (int i = 0; i < 5; ++i) {
    auto start = std::chrono::steady_clock::now();
    auto output = run(command);
    auto ms = std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - start)
                  .count();
    elapsed.push_back(ms);
    durations.push(Json::real(ms));
    auto observed = normalize(output);
    if (i)
      require(observed.dump() == reference.dump(),
              "Non-repeatable probe output");
    else
      reference = observed;
  }
  std::sort(elapsed.begin(), elapsed.end());
  result.set("repeats", Json::number(elapsed.size()));
  result.set("result", reference);
  result.set("wall_ms", durations);
  result.set("median_wall_ms", Json::real(elapsed[elapsed.size() / 2]));
  return result;
}

Json ranked_ids(const std::string &raw) {
  auto rows = split(raw, '\n');
  require(rows.size() == 109 && rows.front() == "schema 2",
          "Expected 108 schema-2 probes");
  // Preserve the frozen receipt's JSON list encoding, including comma spacing.
  std::string encoded = "[";
  bool any_hits = false;
  for (std::size_t i = 1; i < rows.size(); ++i) {
    auto fields = split(rows[i], '|');
    require(fields.size() >= 5 &&
                std::stol(fields[4]) == static_cast<long>(fields.size() - 5),
            "Truncated ranking probe");
    any_hits |= fields.size() > 5;
    encoded += i == 1 ? "[" : ", [";
    for (std::size_t j = 0; j < fields.size(); ++j) {
      if (j >= 5) {
        auto score = fields[j].rfind(',');
        require(score != std::string::npos, "Missing hit score");
        fields[j].resize(score);
      }
      encoded += j ? ", " : "";
      // The original receipt hashed an ASCII JSON encoding with UTF-16 escapes.
      auto escaped =
          icu::UnicodeString::fromUTF8(Json::string(fields[j]).dump());
      std::ostringstream quoted;
      for (int32_t n = 0; n < escaped.length(); ++n) {
        auto ch = escaped[n];
        if (ch < 0x80)
          quoted << static_cast<char>(ch);
        else
          quoted << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                 << static_cast<unsigned>(ch);
      }
      encoded += quoted.str();
    }
    encoded += "]";
  }
  require(any_hits, "All probes returned empty rankings");
  return Json::string(sha256(encoded + "]"));
}

std::string file_hash(const fs::path &path) {
  return run({"sha256sum", "--", path}).substr(0, 64);
}

void save(const fs::path &path, const std::string &text) {
  std::ofstream out(path);
  out.exceptions(std::ios::failbit | std::ios::badbit);
  out << text;
  out.close();
}

Json collect(const fs::path &repo, const fs::path &corpus, const fs::path &pack,
             const fs::path &work) {
  run({"mountpoint", "-q", corpus.parent_path()});
  auto active = corpus / "boilerplate/active";
  auto bundle = fs::canonical(active);
  auto manifest = file_hash(bundle / "SHA256SUMS");
  run({"sha256sum", "--strict", "--check", "--quiet", "SHA256SUMS"}, bundle);
  auto runner = repo / "experiments/boilerplate/integrated";
  auto schema = bundle / "providers/contracts.json";
  auto contracts = Json::parse(read_file(schema));
  const char *override_dir = std::getenv("UNLLM_TANTIVY_REFERENCE_DIR");
  auto ref =
      (override_dir ? fs::path(override_dir) : repo / "search/target/release") /
      "libunllm_search.a";
  auto probe_source = repo / "tests/cpp_migration/ranked_probe.cpp";
  auto probe = work / "reference";
  run({"c++", probe_source, ref, "-lsqlite3", "-ldl", "-lpthread", "-lm", "-o",
       probe});
  auto fixture = work / "fixture";
  fs::copy(pack, fixture, fs::copy_options::recursive);
  auto index = fixture / "tantivy";
  auto search = sample({probe, index}, ranked_ids);
  auto native = sample({repo / "build/unllm_ranked_probe", index}, ranked_ids);
  require(search["result"].text() == native["result"].text(),
          "Ranked passage IDs differ");
  auto request = work / "request.txt";
  save(request, "Reverse the order of the input lines.\n");
  auto vocab = sample(
      {"bash", runner / "vocabulary.sh", schema, request}, [](const auto &out) {
        auto outcomes = Json::parse(out)["outcomes"];
        require(outcomes.contains("reverse_order"), "Missing reverse_order");
        std::vector<std::string> names;
        for (auto &[key, value] : outcomes.members())
          names.push_back(key);
        std::sort(names.begin(), names.end());
        return strings(names);
      });
  std::map<std::string, std::vector<std::string>> facts{
      {"source",
       {"0\tproduces\tproducer\titems", "1\taccepts\tconsumer\titems",
        "2\taccepts\tdistractor\tother"}},
      {"inverse", {}},
      {"transitive", {}},
      {"arg_domain", {}},
      {"arg_range", {}}};
  Json counts = Json::object();
  for (const auto &[name, rows] : facts) {
    std::string body;
    for (const auto &row : rows)
      body += row + "\n";
    save(work / (name + ".facts"), body);
    counts.set(name, Json::number(rows.size()));
  }
  auto rules = repo / "reasoning/souffle/background.dl";
  auto logic = sample(
      {repo / ".deps/bin/souffle", "-F", work, "-D", work, rules},
      [&](const auto &) {
        auto rows = split(read_file(work / "closure.csv"), '\n');
        std::sort(rows.begin(), rows.end());
        require(rows ==
                    std::vector<std::string>{"accepts\tconsumer\titems",
                                             "accepts\tdistractor\tother",
                                             "compatible\tproducer\tconsumer",
                                             "produces\tproducer\titems"},
                "Wrong background closure");
        return strings(rows);
      });
  require(fs::canonical(active) == bundle &&
              file_hash(bundle / "SHA256SUMS") == manifest,
          "Active generation changed");
  Json inventories = Json::object(), receipt = Json::object(),
       hashes = Json::object();
  inventories.set(
      "cards",
      Json::number(Json::parse(read_file(bundle / "catalog.json")).size()));
  inventories.set(
      "components",
      Json::number(Json::parse(read_file(bundle / "components.json")).size()));
  inventories.set("provider_entries",
                  Json::number(contracts["providers"].size()));
  inventories.set("outcome_entries",
                  Json::number(contracts["outcomes"].size()));
  for (const auto &p :
       {schema, pack / "shard-000.sqlite", pack / "shard-001.sqlite",
        pack / "tantivy/meta.json", ref, probe_source, runner / "vocabulary.sh",
        runner / "effective-contracts.sh", rules,
        repo / "build/unllm_ranked_probe",
        repo / ".deps/native/usr/bin/souffle"})
    hashes.set(p.string(), Json::string(file_hash(p)));
  receipt.set("bundle", Json::string(bundle));
  receipt.set("manifest_sha256", Json::string(manifest));
  receipt.set("counts", inventories);
  receipt.set("sqlite_outcome_vocabulary", vocab);
  receipt.set("tantivy_108", search);
  receipt.set("xapian_108", native);
  receipt.set("souffle_background", logic);
  receipt.set("fact_counts", counts);
  receipt.set("inputs_sha256", hashes);
  return receipt;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc < 2)
    throw std::runtime_error(
        "Usage: v5-baseline OUTPUT [--corpus DIR] [--rank-fixture DIR]");
  fs::path corpus = std::getenv("CORPUS_ROOT")
                        ? std::getenv("CORPUS_ROOT")
                        : "/run/media/whisper/UNLLM_CORPUS/unllm";
  fs::path repo = UNLLM_SOURCE_DIR, pack;
  for (int i = 2; i < argc; i += 2) {
    require(i + 1 < argc, "Missing option value");
    std::string option = argv[i];
    if (option == "--corpus")
      corpus = argv[i + 1];
    else if (option == "--rank-fixture")
      pack = argv[i + 1];
    else
      throw std::runtime_error("Unknown option " + option);
  }
  if (pack.empty())
    pack = fs::path(
               split(read_file(repo / ".state/cpp-migration/rank-parity.path"),
                     '\n')
                   .at(0)) /
           "pack";
  auto output = fs::absolute(argv[1]);
  require(fs::create_directory(output), "Output directory already exists");
  auto work = output / "scratch";
  fs::create_directory(work);
  save(output / "baseline.json",
       collect(repo, fs::canonical(corpus), fs::canonical(pack), work).dump() +
           "\n");
  fs::remove_all(work);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
