// Exercise the actual decoding grammar against independent Draft 2020-12
// fixtures.
#include "unllm/symbolic/process.h"
#include <QTemporaryDir>
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace unllm::native;
namespace fs = std::filesystem;
int main(int argc, char **argv) try {
  if (argc != 2)
    throw std::runtime_error(
        "Usage: brick-decoder-check PATH_TO_AJV_2020_MODULE");
  const auto module = fs::canonical(argv[1]);
  const fs::path dir = DECODER_SOURCE_DIR,
                 inputs = dir.parent_path() / "component-trial/providers";
  const auto contracts = Json::parse(read_file(inputs / "contracts.json"));
  const auto cases = Json::parse(read_file(dir / "decoder-fixtures.json"));
  QTemporaryDir tmp;
  if (!tmp.isValid())
    throw std::runtime_error("Cannot create fixture directory");
  const fs::path work(tmp.path().toStdString());
  unsigned passed = 0;
  for (auto &[name, fixtures] : cases.members()) {
    auto vocabulary = Json::object(), providers = contracts;
    if (name == "extended") {
      auto extra = providers["providers"];
      extra.push(
          Json::parse(R"({"effect":"original_bytes","to":"decoded_bytes"})"));
      providers.set("providers", extra);
    }
    vocabulary.set("profile", Json::string("sequence"));
    vocabulary.set("outcomes",
                   name == "rows"
                       ? Json::parse(read_file(dir / "row-outcomes.json"))
                       : contracts["outcomes"]);
    std::ofstream(work / "providers.json") << providers.dump();
    std::ofstream(work / "vocab.json") << vocabulary.dump();
    auto compiled =
        Process({"jq", "--slurpfile", "providers", work / "providers.json",
                 "--slurpfile", "adapters", dir / "adapters.json",
                 "--slurpfile", "runtime", dir / "cli-guarantees.json",
                 "--slurpfile", "library", inputs / "library.json", "-f",
                 dir / "interpret-schema.jq", work / "vocab.json"})
            .finish(after_ms(30000));
    if (compiled.exit_code)
      throw std::runtime_error(compiled.err);
    std::ofstream(work / "schema.json") << compiled.out;
    std::ofstream(work / "cases.json") << fixtures.dump();
    // Ajv supplies the independent standard validator. The driver feeds its
    // public API JSON.
    auto checked =
        Process(
            {"node", "-p",
             R"(const check = new (require(process.argv[1]))({strict:false}).compile(require(process.argv[2])); JSON.stringify(require(process.argv[3]).map(([,x]) => check(x))))",
             module, work / "schema.json", work / "cases.json"})
            .finish(after_ms(45000));
    if (checked.exit_code)
      throw std::runtime_error(checked.err);
    const auto flags = Json::parse(checked.out);
    if (!flags.is_array() || flags.size() != fixtures.size())
      throw std::runtime_error("Incomplete validator result");
    for (size_t i = 0; i < fixtures.size(); ++i) {
      if (!flags.at(i).is_boolean() ||
          flags.at(i).flag() != fixtures.at(i).at(0).flag())
        throw std::runtime_error(name + " fixture " + std::to_string(i) +
                                 " disagrees");
      ++passed;
    }
  }
  std::cout << passed << " decoder fixtures passed\n";
  return 0;
} catch (const std::exception &err) {
  std::cerr << err.what() << '\n';
  return 1;
}
