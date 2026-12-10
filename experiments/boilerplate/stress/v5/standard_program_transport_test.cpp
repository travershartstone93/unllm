#include "standard_program_sql.h"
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

  auto date_shift = document(R"({
    "schema":"unllm.relational-sql-signature/1","kind":"scalar",
    "arguments":[{"role":"left","type":"date"},{"role":"right","type":"int4"}],
    "result":{"role":"result","type":"date"},
    "domain":{"arity":2,"basis":"ordered_signed_scalar_signature_and_bounded_reference","strict":true}
  })");
  const auto relational = sql::signature_from(date_shift);
  require(relational.arguments.size() == 2 && relational.arguments[0].scalar == sql::Scalar::date &&
              relational.arguments[1].scalar == sql::Scalar::int4 && relational.result.scalar == sql::Scalar::date &&
              relational.domain == sql::Domain::postgres_strict,
          "Relational date shift lost its ordered argument or result types");
  auto arguments = date_shift["arguments"].toArray();
  arguments[1] = document(R"({"role":"left","type":"int4"})");
  date_shift["arguments"] = arguments;
  bool refused_duplicate_role = false;
  try {
    (void)sql::signature_from(date_shift);
  } catch (const std::runtime_error &) {
    refused_duplicate_role = true;
  }
  require(refused_duplicate_role, "Relational signature admitted a duplicate role");

  auto aggregate = document(R"({
    "schema":"unllm.relational-sql-signature/1","kind":"aggregate",
    "arguments":[{"role":"value","type":"DOUBLE"}],"result":{"role":"result","type":"DOUBLE"},
    "domain":{"arity":1,"kind":"aggregate","maximum_nested_collection_length":8,
      "maximum_scalar_absolute_numeric":128,"maximum_series_length":16,"maximum_text_bytes":128,
      "units":"bounded unitless sample","expanding_domain":"bounded series"}
  })");
  const auto series = sql::signature_from(aggregate);
  require(series.series_length == 16 && series.arguments[0].scalar == sql::Scalar::floating,
          "Relational aggregate lost its series bound or element type");
  aggregate["kind"] = "scalar";
  bool refused_crossed_aggregate = false;
  try {
    (void)sql::signature_from(aggregate);
  } catch (const std::runtime_error &) {
    refused_crossed_aggregate = true;
  }
  require(refused_crossed_aggregate, "Relational aggregate admitted a crossed domain");
} catch (const std::exception &error) {
  std::fprintf(stderr, "%s\n", error.what());
  return 1;
}
