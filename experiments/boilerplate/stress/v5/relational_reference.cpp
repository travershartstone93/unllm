#include "relational_reference.h"
#include <QStringDecoder>
#include <charconv>
#include <regex>

namespace v5::relational_reference {
namespace {
void fields(const Json &object, std::initializer_list<const char *> names) {
  check(object.is_object() && object.size() == names.size(), "Unexpected typed relational fields");
  for (const auto *name : names) check(object.contains(name), "Missing typed relational field " + std::string(name));
}

const std::map<std::string, std::pair<std::string, std::vector<std::string>>> domains{
  {"text", {"text", {"", "aba", "ababa", " éé ", "é😀", "é", "ABC", "  a-b_\t", "'; SELECT 1; --"}}},
  {"ascii", {"text", {"", "ABab", "a B-c", "StraSSE", "a_b", " A\t", "zZ"}}},
  {"literal", {"text", {"", "a", "ab", "é", " ", "b", "😀"}}},
  {"nonempty_literal", {"text", {"a", "ab", "é", " ", "b", "😀"}}},
  {"small_int", {"int8", {"-16", "-5", "-1", "0", "1", "2", "7", "16"}}},
  {"nonzero_int", {"int8", {"-7", "-2", "-1", "1", "2", "7", "9"}}},
  {"exact_int64", {"int8", {"-9223372036854775807", "-9007199254740993", "-7", "0", "7", "9007199254740993", "9223372036854775807"}}},
  {"signed_count", {"int4", {"-6", "-2", "-1", "0", "1", "2", "4", "9"}}},
  {"count", {"int4", {"0", "1", "2", "3", "6", "9", "18"}}},
  {"offset", {"int4", {"1", "2", "3", "5", "9", "18"}}},
  {"nonzero_offset", {"int4", {"-5", "-2", "-1", "1", "2", "3", "6"}}},
  {"scale", {"int4", {"-2", "-1", "0", "1", "2", "4", "6"}}},
  {"decimal", {"numeric", {"-17.500", "-2.5", "-0.005", "0.000", "0.005", "2.5", "3.1250", "17.50"}}}
};

Json typed(const std::string &type, const Json &value) { return object({{"type", s(type)}, {"value", value}}); }

bool valid_text(const std::string &value) {
  QStringDecoder decoder(QStringDecoder::Utf8);
  (void)QString(decoder(QByteArrayView(value.data(), value.size())));
  return value.size() <= 8192 && value.find('\0') == value.npos && !decoder.hasError();
}

std::int64_t integer(const std::string &value) {
  std::int64_t number = 0;
  const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
  check(error == std::errc{} && end == value.data() + value.size() && std::to_string(number) == value,
        "Noncanonical integer or outside signed int64");
  return number;
}

std::string decimal(std::string value) {
  if (value.find('.') != value.npos) {
    while (value.ends_with('0')) value.pop_back();
    if (value.ends_with('.')) value.pop_back();
  }
  return value == "-0" ? "0" : value;
}

void validate_argument(const Json &value, const std::string &name) {
  const auto &type = domains.at(name).first;
  (void)normalize_value(value, type, "exact");
  const auto raw = value["value"];
  if (raw.null()) return;
  const auto bytes = raw.text();
  if (type == "text") {
    check(bytes.size() <= 256 && (name != "nonempty_literal" || !bytes.empty()), "Text argument exceeds its bounded domain");
    if (name == "ascii") check(std::ranges::all_of(bytes, [](unsigned char c) { return c <= 127; }), "Expected ASCII text");
  } else if (type == "int4" || type == "int8") {
    const auto number = integer(bytes);
    if (name == "signed_count") check(number >= -64 && number <= 64, "Signed count outside [-64,64]");
    if (name == "count") check(number >= 0 && number <= 64, "Count outside [0,64]");
    if (name == "offset") check(number >= 1 && number <= 64, "Offset outside [1,64]");
    if (name == "nonzero_offset") check(number >= -64 && number <= 64 && number != 0, "Invalid nonzero offset");
    if (name == "scale") check(number >= -6 && number <= 6, "Scale outside [-6,6]");
    if (name == "small_int" || name == "nonzero_int")
      check(number >= -1000000 && number <= 1000000 && (name != "nonzero_int" || number != 0), "Integer outside bounded arithmetic domain");
    if (name == "exact_int64")
      check(number != INT64_MIN, "The minimum signed integer is outside the symmetric domain");
  } else {
    check(std::regex_match(bytes, std::regex("-?(0|[1-9][0-9]{0,11})(\\.[0-9]{1,6})?")), "Decimal outside the bounded fixed-point domain");
  }
}

Json normalized_outcome(const Json &row, const Json &descriptor) {
  const auto status = required_text(row, "status");
  if (status == "value") {
    fields(row, {"status", "value"});
    return object({{"status", s(status)}, {"value", normalize_value(row["value"], required_text(descriptor, "result"),
      required_text(descriptor, "comparison"))}});
  }
  if (status == "error") {
    fields(row, {"status", "sqlstate"});
    check(std::regex_match(required_text(row, "sqlstate"), std::regex("[A-Z0-9]{5}")), "Invalid relational SQLSTATE");
  } else {
    check(status == "unsupported", "Unknown relational outcome");
    fields(row, {"status", "reason"});
    check(row["reason"].is_string() && !row["reason"].text().empty() && row["reason"].text().size() <= 256,
          "Missing bounded unsupported reason");
  }
  return row;
}
} // namespace

Json normalize_value(const Json &value, const std::string &type, const std::string &comparison) {
  fields(value, {"type", "value"});
  check(value["type"].text() == type, "Relational type mismatch");
  const auto scalar = value["value"];
  if (scalar.null()) return value;
  check(scalar.is_string(), "Relational values use exact string encodings");
  const auto raw = scalar.text();
  if (type == "text") check(valid_text(raw), "Invalid or oversized UTF-8 result");
  else if (type == "bool") check(raw == "true" || raw == "false", "Invalid Boolean encoding");
  else if (type == "numeric") {
    check(raw.size() <= 48 && std::regex_match(raw, std::regex("-?(0|[1-9][0-9]*)(\\.[0-9]+)?")), "Invalid decimal encoding");
    if (comparison == "decimal_value") return typed(type, s(decimal(raw)));
  } else {
    check(type == "int4" || type == "int8", "Unsupported scalar type");
    const auto number = integer(raw);
    check(type == "int8" || (number >= INT32_MIN && number <= INT32_MAX), "Value outside signed int32");
  }
  return value;
}

Operations read_operations(const Json &policy) {
  check(policy["schema"].text() == "unllm.postgresql-reference-policy/1" && policy["operations"].is_array() &&
            policy["operations"].size() > 0 && policy["operations"].size() <= 96, "Unsupported PostgreSQL reference policy");
  Operations result;
  for (const auto &row : policy["operations"].items()) {
    fields(row, {"id", "function", "section", "arguments", "result", "comparison", "meaning"});
    Operation operation{required_text(row, "id"), required_text(row, "function"), required_text(row, "section"),
      required_text(row, "result"), required_text(row, "comparison"), {}, {}, row};
    check(std::regex_match(operation.id, std::regex("[a-z][a-z0-9_.-]{1,95}")) &&
              std::regex_match(operation.function, std::regex("[a-z][a-z0-9_]{0,48}")) &&
              !operation.function.starts_with("pg_") && operation.function.find("regexp") == operation.function.npos &&
              (operation.section == "functions-string" || operation.section == "functions-math") &&
              !required_text(row, "meaning").empty() && row["arguments"].is_array() &&
              row["arguments"].size() >= 1 && row["arguments"].size() <= 3,
          "Operation exceeds the documented scalar function policy");
    const std::set<std::string> result_types{"text", "int4", "int8", "bool", "numeric"};
    check(result_types.contains(operation.result) &&
              (operation.comparison == "exact" || (operation.comparison == "decimal_value" && operation.result == "numeric")),
          "Unsupported relational result or comparison");
    std::set<std::string> roles;
    for (const auto &arg : row["arguments"].items()) {
      fields(arg, {"role", "type", "domain"});
      const auto role = required_text(arg, "role"), type = required_text(arg, "type"), domain = required_text(arg, "domain");
      check(std::regex_match(role, std::regex("[a-z][a-z0-9_]{0,48}")) && roles.insert(role).second &&
                domains.contains(domain) && domains.at(domain).first == type, "Argument role or type crosses its domain");
      operation.types.push_back(type);
      operation.domains.push_back(domain);
    }
    check(result.emplace(operation.id, operation).second, "Repeated relational semantic identity");
  }
  return result;
}

Json cases_for(const Operations &operations, const Json &fresh) {
  auto cases = Json::array();
  if (!fresh.null()) {
    fields(fresh, {"schema", "rows"});
    check(fresh["schema"].text() == "unllm.relational-inputs/1" && fresh["rows"].is_array() &&
              fresh["rows"].size() > 0 && fresh["rows"].size() <= 4096, "Invalid relational input cohort");
    std::set<std::string> ids;
    for (const auto &row : fresh["rows"].items()) {
      fields(row, {"id", "operation", "arguments"});
      const auto id = required_text(row, "id"), name = required_text(row, "operation");
      check(std::regex_match(id, std::regex("[A-Za-z0-9_.-]{1,96}")) && ids.insert(id).second &&
                operations.contains(name) && row["arguments"].is_array() &&
                row["arguments"].size() == operations.at(name).types.size(), "Unknown operation, row identity or arity");
      for (std::size_t i = 0; i < row["arguments"].size(); ++i)
        validate_argument(row["arguments"].at(i), operations.at(name).domains.at(i));
      cases.push(row);
    }
    return cases;
  }
  for (const auto &[name, operation] : operations) {
    std::vector<std::vector<std::string>> pools;
    for (const auto &domain : operation.domains) pools.push_back(domains.at(domain).second);
    std::set<std::string> seen;
    const auto add = [&](const Json &args) {
      if (!seen.insert(canonical(args)).second) return;
      cases.push(object({{"id", s(name + "." + std::to_string(seen.size()))}, {"operation", s(name)}, {"arguments", args}}));
    };
    // Cross the first two argument pools, rotating the third to expose operand order.
    for (std::size_t i = 0; i < pools[0].size(); ++i)
      for (std::size_t j = 0; j < (pools.size() > 1 ? pools[1].size() : 1); ++j) {
        auto args = Json::array();
        args.push(typed(operation.types[0], s(pools[0][i])));
        if (pools.size() > 1) args.push(typed(operation.types[1], s(pools[1][j])));
        if (pools.size() > 2) args.push(typed(operation.types[2], s(pools[2][(i + j) % pools[2].size()])));
        add(args);
      }
    for (std::size_t i = 0; i < pools.size(); ++i) {
      auto args = Json::array();
      for (std::size_t j = 0; j < pools.size(); ++j)
        args.push(typed(operation.types[j], i == j ? Json{} : s(pools[j].back())));
      add(args);
    }
  }
  check(cases.size() <= 4096, "Relational witness grid exceeds its bound");
  return cases;
}

Json compare(const Json &reference, const std::string &pin, const Json &observed) {
  check(reference["schema"].text() == "unllm.postgresql-reference/1" &&
            observed["schema"].text() == "unllm.relational-observations/1" &&
            observed["reference_sha256"].text() == pin && observed["rows"].is_array() &&
            observed["rows"].size() <= reference["rows"].size(), "Observation crosses its pinned reference cohort");
  const auto descriptors = index(reference["operations"], "id");
  const auto supplied = index(observed["rows"], "id");
  auto outcomes = Json::array(), score = Json::array();
  std::map<std::string, std::map<std::string, std::size_t>> counts;
  std::map<std::string, std::set<std::string>> agreements;
  std::size_t joined = 0;
  for (const auto &expected : reference["rows"].items()) {
    const auto id = required_text(expected, "id"), name = required_text(expected, "operation");
    const auto found = supplied.find(id);
    auto row = object({{"id", s(id)}, {"operation", s(name)}, {"expected", expected["outcome"]}});
    std::string status = "unobserved";
    if (found != supplied.end()) {
      ++joined;
      check(equal(found->second["operation"], expected["operation"]) &&
                equal(found->second["arguments"], expected["arguments"]), "Observation crosses the exact typed inputs");
      const auto want = normalized_outcome(expected["outcome"], descriptors.at(name));
      const auto actual = normalized_outcome(found->second["outcome"], descriptors.at(name));
      row.set("observed", actual);
      if (want["status"].text() == "unsupported") status = "reference_unsupported";
      else if (actual["status"].text() == "unsupported") status = "unsupported";
      else if (!equal(actual, want)) {
        status = "counterexample";
        row.set("arguments", expected["arguments"]);
      } else if (want["status"].text() == "error") status = "matched_error";
      else {
        status = "matched_value";
        if (!want["value"]["value"].null()) agreements[name].insert(canonical(want["value"]));
      }
    }
    counts[name][status]++;
    row.set("disposition", s(status));
    outcomes.push(row);
  }
  check(joined == supplied.size(), "Observation contains unknown case identities");
  for (const auto &[name, _] : descriptors) {
    const auto &tally = counts[name];
    auto statuses = Json::object();
    for (const auto &[status, count] : tally) statuses.set(status, n(count));
    const auto state = tally.contains("counterexample") ? "differentiated" :
      agreements[name].size() < 2 || tally.contains("unobserved") || tally.contains("unsupported") ||
      tally.contains("reference_unsupported") ?
        "coverage_pending" : "bounded_agreement_review";
    score.push(object({{"operation", s(name)}, {"disposition", s(state)}, {"case_counts", statuses},
      {"distinct_matching_values", n(agreements[name].size())}}));
  }
  return object({{"schema", s("unllm.relational-cross-engine-review/1")}, {"reference_sha256", s(pin)},
      {"observed_provenance", observed["engine"]}, {"operations", score}, {"rows", outcomes},
      {"joined_rows", n(joined)}, {"reference_rows", n(reference["rows"].size())}, {"qualification_credit", n(0)}});
}

Json alias_review(const Json &reference) {
  const auto profiles = index(reference["operations"], "id");
  std::map<std::string, Entries> observations;
  for (const auto &row : reference["rows"].items())
    observations[row["operation"].text()].emplace(canonical(row["arguments"]), row);
  auto groups = Json::array();
  for (auto a = profiles.begin(); a != profiles.end(); ++a)
    for (auto z = std::next(a); z != profiles.end(); ++z) {
      const auto &left = a->second, &right = z->second;
      if (left["status"].text() != "documented_native_overload" || right["status"].text() != "documented_native_overload" ||
          !equal(left["result"], right["result"]) || left["arguments"].size() != right["arguments"].size()) continue;
      bool compatible = true;
      for (std::size_t i = 0; i < left["arguments"].size(); ++i) {
        const auto x = left["arguments"].at(i), y = right["arguments"].at(i);
        compatible &= equal(x["type"], y["type"]) && equal(x["role"], y["role"]);
      }
      if (!compatible) continue;
      const auto shared_symbol = equal(left["catalog"]["native_symbol"], right["catalog"]["native_symbol"]);
      std::size_t compared = 0;
      std::set<std::string> values;
      Json difference;
      for (const auto &[input, lhs] : observations[a->first]) {
        const auto match = observations[z->first].find(input);
        if (match == observations[z->first].end()) continue;
        const auto lvalue = lhs["outcome"], rvalue = match->second["outcome"];
        if (lvalue["status"].text() == "unsupported" || rvalue["status"].text() == "unsupported") continue;
        ++compared;
        if (!equal(lvalue, rvalue) && difference.null())
          difference = object({{"arguments", lhs["arguments"]}, {"left", lvalue}, {"right", rvalue}});
        else if (equal(lvalue, rvalue) && lvalue["status"].text() == "value" && !lvalue["value"]["value"].null())
          values.insert(canonical(lvalue["value"]));
      }
      if (!shared_symbol && values.size() < 2 && difference.null()) continue;
      const auto status = !difference.null() ? "differentiated" : shared_symbol ?
        (equal(left["arguments"], right["arguments"]) ? "same_signed_implementation" : "shared_implementation_distinct_domain") :
        "bounded_overlap_review";
      groups.push(object({{"left", s(a->first)}, {"right", s(z->first)}, {"disposition", s(status)},
          {"common_cases", n(compared)}, {"distinct_matching_values", n(values.size())}, {"counterexample", difference}}));
    }
  return groups;
}

Json wire_observations(const Json &reference, const std::string &pin, const Json &evidence) {
  check(reference["schema"].text() == "unllm.postgresql-reference/1" &&
            evidence["schema"].text() == "unllm.relational-wire-observation/1" && evidence["engine"].is_object(),
        "Invalid native file observation evidence");
  const auto name = required_text(evidence, "operation");
  const auto operations = index(reference["operations"], "id");
  check(operations.contains(name), "Native file observation has no typed reference operation");
  const auto &op = operations.at(name);
  const auto type = required_text(op, "result");
  const auto input = document(evidence["input"]), output = document(evidence["output"]);
  check(input["schema"].text() == "unllm.standard-arguments/1" && output["schema"].text() == "unllm.standard-results/1" &&
            input["rows"].is_array() && output["rows"].is_array() && input["rows"].size() == output["rows"].size() &&
            input["rows"].size() > 0 && input["rows"].size() <= 256, "Native file output does not preserve the input row set");
  const auto typed_from_wire = [](const Json &raw, const std::string &type) {
    Json data;
    if (!raw.null()) {
      if (type == "text") { check(raw.is_string(), "Expected a native text value"); data = raw; }
      else if (type == "bool") { check(raw.is_boolean(), "Expected a native Boolean value"); data = s(raw.flag() ? "true" : "false"); }
      else if (type == "numeric") {
        check(raw.is_object() && raw.size() == 1 && raw["decimal"].is_string(), "Exact numeric requires a native decimal tag");
        data = raw["decimal"];
      } else if (raw.is_integer() && raw.integer() >= -9007199254740991LL && raw.integer() <= 9007199254740991LL) {
        data = s(std::to_string(raw.integer()));
      } else {
        check(type == "int8" && raw.is_object() && raw.size() == 1 && raw["integer"].is_string(), "Expected a native exact integer");
        data = raw["integer"];
      }
    }
    return normalize_value(typed(type, data), type, "exact");
  };
  const auto expected = index(reference["rows"], "id");
  std::set<std::string> ids;
  auto rows = Json::array();
  for (std::size_t i = 0; i < input["rows"].size(); ++i) {
    const auto given = input["rows"].at(i), arrived = output["rows"].at(i);
    const auto id = required_text(given, "id");
    check(ids.insert(id).second && expected.contains(id) && expected.at(id)["operation"].text() == name &&
              equal(arrived["id"], given["id"]) && given["arguments"].is_array() &&
              given["arguments"].size() == op["arguments"].size() && arrived["values"].is_array() && arrived["values"].size() == 1,
          "Native result crosses the reference row, argument shape or result arity");
    auto args = Json::array();
    for (std::size_t j = 0; j < given["arguments"].size(); ++j)
      args.push(typed_from_wire(given["arguments"].at(j), op["arguments"].at(j)["type"].text()));
    check(equal(args, expected.at(id)["arguments"]), "Native input crosses the exact reference argument values");
    rows.push(object({{"id", s(id)}, {"operation", s(name)}, {"arguments", args}, {"outcome", object({{"status", s("value")},
      {"value", typed_from_wire(arrived["values"].at(0), type)}})}}));
  }
  return object({{"schema", s("unllm.relational-observations/1")}, {"reference_sha256", s(pin)},
      {"engine", evidence["engine"]}, {"input", evidence["input"]}, {"output", evidence["output"]}, {"rows", rows}});
}
} // namespace v5::relational_reference
