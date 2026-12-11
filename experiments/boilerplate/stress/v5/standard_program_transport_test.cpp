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
    throw std::runtime_error("Unexpectedly admitted invalid standard file");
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

#ifdef UNLLM_SQL_FILE_RUNTIME
  const auto typed_value = [](const char *raw, sql::Type type, const sql::Signature &sig, bool output, bool accepted) {
    bool admitted = true;
    try {
      ::Json::CharReaderBuilder parser;
      const std::unique_ptr<::Json::CharReader> reader(parser.newCharReader());
      sql::Wire value;
      std::string errors;
      require(reader->parse(raw, raw + std::char_traits<char>::length(raw), &value, &errors), "Bad test literal");
      sql::value_from(value, type, sig, output);
    } catch (const std::runtime_error &) {
      admitted = false;
    }
    require(admitted == accepted, raw);
  };
  const auto line = sql::type_from("line", relational.domain, false);
  typed_value(R"({"line":[-1,-2,1]})", line, relational, false, true);
  typed_value(R"({"line":[0,0,3]})", line, relational, false, false);
  typed_value(R"({"line":[1,0,1000001]})", line, relational, false, false);
  const auto inet = sql::type_from("inet", relational.domain, false);
  typed_value(R"({"inet":"2001:db8::a/64"})", inet, relational, false, true);
  typed_value(R"({"inet":"192.0.2.3/33"})", inet, relational, false, false);
  const auto cidr = sql::type_from("cidr", relational.domain, true);
  typed_value(R"({"cidr":"192.0.2.0/24"})", cidr, relational, true, true);
  typed_value(R"({"cidr":"192.0.2.3/24"})", cidr, relational, true, false);
  typed_value(R"({"inet":"192.0.2.0/24"})", cidr, relational, true, false);
  const auto numeric = sql::type_from("numeric", relational.domain, false);
  typed_value(R"({"decimal":"-12.1234567890"})", numeric, relational, false, true);
  typed_value(R"({"decimal":"-12.12345678901"})", numeric, relational, false, false);
  typed_value(R"({"decimal":"-12.12345678901234567890"})", numeric, relational, true, true);
  typed_value(R"({"decimal":"1e10"})", numeric, relational, false, false);
  const auto fixed = sql::type_from("DOUBLE[3]", series.domain, false);
  typed_value(R"({"array":[1.0,2.0,3.0]})", fixed, series, false, true);
  typed_value(R"({"array":[1.0,2.0]})", fixed, series, false, false);
  typed_value(R"({"array":[1.0,2.0,3]})", fixed, series, false, false);
  typed_value(R"({"list":[1.0,2.0,3.0]})", fixed, series, false, false);
  const auto interval = sql::type_from("INTERVAL", series.domain, true);
  typed_value(R"({"interval":"-1000 years -3 days 00:01:00"})", interval, series, true, true);
  typed_value(R"({"interval":"-00:01:60"})", interval, series, true, false);
  typed_value(R"({"interval":{"months":0,"days":0,"microseconds":0}})", interval, series, true, false);
  typed_value(R"({"interval":"16 minutes"})", interval, series, false, true);
  typed_value(R"({"interval":"17 minutes"})", interval, series, false, false);
#endif
} catch (const std::exception &error) {
  std::fprintf(stderr, "%s\n", error.what());
  return 1;
}
