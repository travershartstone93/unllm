#include "standard_program_transport.h"
#include <cstdio>

using namespace unllm::standard_program;

int main() try {
  constexpr auto point_signature = R"({"arguments":[["point"],["point"]],"required":2,
                                     "values":[["point"]],"nonzero_arguments":[]})";
  auto signature = signature_from(document(point_signature));
  const auto input = [](const QByteArray &arguments) {
    return QByteArray{R"({"schema":"unllm.standard-arguments/1","rows":[{"id":"point","arguments":)"} +
           arguments + "}]}";
  };
  const auto good = input(R"([{"point":[1000000,-1000000]},{"point":[-2.5,0]}])");
  const auto ids = validate_file(good, signature);
  require(ids == QStringList{"point"}, "Point lost its row identity");
  const auto result = R"({"schema":"unllm.standard-results/1","rows":[{"id":"point",
                        "values":[{"point":[1999997.5,-2000000]}]}]})";
  require(validate_file(result, signature, &ids) == ids, "Finite output may exceed the input magnitude");

  const auto refuses = [](const QByteArray &file, const Signature &shape, const QStringList *out_ids = nullptr) {
    try {
      (void)validate_file(file, shape, out_ids);
    } catch (const std::runtime_error &) {
      return;
    }
    throw std::runtime_error("Unexpectedly admitted invalid point file");
  };
  for (const auto *arguments : {
      R"([{"vector":[1,2]},{"point":[0,0]}])",
      R"([{"point":[1]},{"point":[0,0]}])",
      R"([{"point":[1,"2"]},{"point":[0,0]}])",
      R"([{"point":[true,2]},{"point":[0,0]}])",
      R"([{"point":[1e999,2]},{"point":[0,0]}])",
      R"([{"point":[-1000000.01,2]},{"point":[0,0]}])",
      R"([null,{"point":[0,0]}])"})
    refuses(input(arguments), signature);
  auto limits = signature;
  limits.limits.magnitude = 100;
  refuses(good, limits);
  limits = signature;
  limits.limits.tree_nodes = 2;
  refuses(good, limits);
  limits = signature;
  limits.limits.depth = 0;
  refuses(good, limits);
  limits = signature;
  limits.limits.sequence_length = 1;
  refuses(good, limits);
  const auto wrong_output = QByteArray{result}.replace("\"point\":[", "\"vector\":[");
  refuses(wrong_output, signature, &ids);

  const auto legacy = signature_from(document(R"({"arguments":[["list"],["integer"]],"required":2,
                                                 "values":[["integer"]],"nonzero_arguments":[]})"));
  const auto tagged = R"([{"list":[{"char":32},{"ratio":[3,7]},{"vector":[true,1]},null]},
                          {"integer":"1234567890123456789012"}])";
  require(validate_file(input(tagged), legacy) == ids, "Legacy tagged transport changed");
  refuses(input(R"([{"list":[{"point":[1,2]}]},123])"), legacy);
} catch (const std::exception &error) {
  std::fprintf(stderr, "%s\n", error.what());
  return 1;
}
