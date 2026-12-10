// H1a experiment. Check implication for two per-record contract predicates.
// This verifier has no catalog writer, planner or guard-emission path.
#include "package_record.h"
#include "unllm/symbolic/record_domain.h"
#include <climits>
#include <cvc5/cvc5.h>
#include <iostream>
#include <optional>
#include <sys/utsname.h>

using namespace v5;
namespace {
using Facts = unllm::native::RecordDomainFacts;
Facts facts(const Json &input) {
  fields_only(input, {"nul_byte_absent", "max_bytes_inclusive", "ascii_byte_records"});
  Facts f;
  if (input.contains("nul_byte_absent")) {
    if (!input["nul_byte_absent"].is_boolean())
      throw Unsupported("Invalid byte-exclusion fact");
    // False supplies no promise of absence.
    f.excludes_nul = input["nul_byte_absent"].flag();
  }
  if (input.contains("ascii_byte_records")) {
    if (!input["ascii_byte_records"].is_boolean())
      throw Unsupported("Invalid ASCII record fact");
    f.seven_bit = input["ascii_byte_records"].flag();
  }
  if (input.contains("max_bytes_inclusive")) {
    auto n = input["max_bytes_inclusive"];
    if (!n.is_integer() || n.integer() < 0 ||
        n.dump() != std::to_string(n.integer()))
      throw Unsupported("Expected an inclusive byte bound representable by a "
                        "nonnegative int64");
    f.upper = n.integer();
  }
  return f;
}
bool solver_implies(Facts given, Facts required) {
  using namespace cvc5;
  TermManager tm;
  Solver solver(tm);
  solver.setLogic("QF_LIA");
  solver.setOption("tlimit-per", "250");
  const auto len = tm.mkConst(tm.getIntegerSort(), "bytes_per_record");
  const auto absent = tm.mkConst(tm.getBooleanSort(), "nul_absent");
  const auto seven_bit = tm.mkConst(tm.getBooleanSort(), "seven_bit");
  solver.assertFormula(tm.mkTerm(Kind::GEQ, {len, tm.mkInteger(0)}));
  auto formula = [&](const Facts &f) {
    auto condition = f.excludes_nul ? absent : tm.mkBoolean(true);
    if (f.seven_bit) condition = condition.andTerm(seven_bit);
    if (f.upper)
      condition = condition.andTerm(
          tm.mkTerm(Kind::LEQ, {len, tm.mkInteger(*f.upper)}));
    return condition;
  };
  solver.assertFormula(formula(given));
  auto result = solver.checkSatAssuming(formula(required).notTerm());
  if (result.isUnknown())
    throw ResourceLimit("Implication inconclusive");
  return result.isUnsat();
}
} // namespace
int main(int argc, char **argv) try {
  if (argc != 3)
    throw Unsupported("Usage: v5-record-refinement FIXTURE SHA256");
  auto input = pinned_json(argv[1], argv[2]);
  auto target = input["target"],
       constraints = input["required_input_facts"].clone();
  utsname host{};
  if (uname(&host) != 0 || target["os"].text() != host.sysname ||
      target["architecture"].text() != host.machine ||
      !target["cxx_int_bits"].is_integer() ||
      target["cxx_int_bits"].integer() != sizeof(int) * CHAR_BIT)
    throw Unsupported("Fixture target differs from the review host");
  if (required_text(constraints, "quantifier") != "each record")
    throw Unsupported("Unsupported fact scope");
  constraints.erase("quantifier");
  const auto required = facts(constraints);
  auto observations = Json::array();
  auto inspect = [&](const Json &given, Facts need, bool expect) {
    const auto values = facts(given);
    const auto native = record_domain_implies(values, need),
               smt = solver_implies(values, need);
    if (native != smt || smt != expect)
      throw Unsupported("Unexpected implication on " + canonical(given));
    observations.push(Json::boolean(smt));
  };
  auto cases = input["examples_for_consumer_review"];
  if (!cases.is_array() || !cases.size())
    throw Unsupported("Missing control table");
  for (auto c : cases.items()) {
    const auto answer = required_text(c, "expected");
    if (answer != "eligible" && answer != "undischarged")
      throw Unsupported("Unknown control outcome");
    inspect(c["facts"], required, answer == "eligible");
  }
  auto limits = facts(Json::parse(R"({"max_bytes_inclusive":64})"));
  inspect(Json::parse(R"({"nul_byte_absent":false,"max_bytes_inclusive":64})"),
          limits, true);
  inspect(Json::parse(R"({"nul_byte_absent":true,"max_bytes_inclusive":65})"),
          limits, false);
  inspect(Json::parse(R"({"nul_byte_absent":true})"), limits, false);
  auto excludes = facts(Json::parse(R"({"nul_byte_absent":true})"));
  inspect(Json::parse(R"({"nul_byte_absent":true})"), excludes, true);
  inspect(Json::parse(R"({"max_bytes_inclusive":16})"), excludes, false);
  auto report = Json::object();
  report.set("schema", Json::string("unllm.record-refinement-experiment/1"));
  report.set("fixture", Json::string(argv[2]));
  report.set("target", target);
  report.set("miner_cases", Json::number(cases.size()));
  report.set("transfer_cases", Json::number(5));
  report.set("facts_discharge_domain", observations);
  report.set("program_admitted", Json::boolean(false));
  std::cout << canonical(report) << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
