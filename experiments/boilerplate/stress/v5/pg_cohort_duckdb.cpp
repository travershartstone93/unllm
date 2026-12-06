#include "original_pg_cohort.h"

namespace v5::relational_reference::pg_cohort {
namespace {
std::string postgres_type(const std::string &duckdb) {
  const std::map<std::string, std::string> conversions{
    {"boolean","bool"},{"smallint","int2"},{"integer","int4"},{"bigint","int8"},{"float","float4"},{"double","float8"},
    {"varchar","text"},{"blob","bytea"},{"date","date"},{"time","time"},{"timestamp","timestamp"},
    {"timestamp with time zone","timestamptz"},{"interval","interval"},{"uuid","uuid"}};
  return conversions.contains(duckdb) ? conversions.at(duckdb) : "";
}

bool same_declared_call(const Json &op, const std::string &name, const Json &signature, const std::string &output) {
  const auto fits = [](const std::string &left, const std::string &right) {
    static const std::set<std::string> ints{"int2","int4","int8"};
    return left == right || (ints.contains(left) && ints.contains(right));
  };
  if (op["status"].text() != "source_joined_original_engine" || op["argument_types"].size() != signature.size() ||
      !fits(op["result"].text(), output)) return false;
  for (std::size_t i = 0; i < signature.size(); ++i)
    if (!fits(op["argument_types"].at(i).text(), signature.at(i).text())) return false;
  if (op["function"].text() == name) return true;
  return std::ranges::any_of(op["operators"].items(), [&](const Json &row) { return row["symbol"].text() == name; });
}
} // namespace

Json duckdb_witnesses(const Json &ref, const Json &scope) {
  const auto handoff = document(ref);
  check(handoff["schema"].text() == "unllm.relational-source-reference-handoff/1" &&
            handoff["stage"].text() == "source_preflight_passed_native_execution_pending",
        "DuckDB witness handoff crosses its source-only approval");
  const auto manifest = document(handoff["manifest"]);
  check(manifest["schema"].text() == "unllm.native-file-program-source/1" && manifest["declarations"].is_array() &&
            manifest["independent"]["candidate_executions"].integer(-1) == 0, "Unknown signed DuckDB source oracle");
  auto cases = Json::array(), joined = Json::array(), dispositions = Json::object();
  std::set<std::string> ids;
  for (const auto &row : manifest["declarations"].items()) {
    const auto status = row["disposition"].text();
    std::string verdict;
    if (status != "prepared_upstream_scalar_source_fragment") verdict = status;
    else {
      const auto claim = row["claim"], source = row["identity"], signature = source["signature"];
      const auto name = required_text(claim, "registered_name"), result = postgres_type(claim["result_type"].text());
      check(equal(claim["input_types"], signature["arguments"]) && equal(claim["result_type"], signature["result"]) &&
                signature["requires_bind_callback"].is_boolean() && !signature["requires_bind_callback"].flag(),
            "Signed upstream declaration crosses its typed signature");
      auto args = Json::array();
      for (const auto &type : claim["input_types"].items()) args.push(s(postgres_type(type.text())));
      const bool missing_roles = args.size() != 1 &&
        (!claim["argument_roles"].is_array() || claim["argument_roles"].size() != args.size());
      std::vector<Json> peers;
      if (!result.empty() && !missing_roles)
        for (const auto &op : scope["operations"].items())
          if (same_declared_call(op, name, args, result)) peers.push_back(op);
      if (missing_roles) verdict = "duckdb_argument_roles_unresolved";
      else if (peers.empty()) verdict = "no_matching_typed_postgresql_call";
      else {
        bool exposed = false;
        std::size_t incompatible = 0, checked = 0;
        for (const auto &batch : row["cases"].items()) {
          if (batch["kind"].text() != "positive") continue;
          (void)absolute_file(batch["join"]);
          const auto given = document(batch["input"]), expected = document(batch["expected"]);
          check(given["schema"].text() == "unllm.standard-arguments/1" && expected["schema"].text() == "unllm.standard-results/1" &&
                    given["rows"].is_array() && expected["rows"].is_array() && given["rows"].size() == expected["rows"].size(),
                "Signed upstream neutral file witness crosses its output");
          for (std::size_t i = 0; i < given["rows"].size(); ++i) {
            const auto g = given["rows"].at(i), e = expected["rows"].at(i);
            const auto values = g["arguments"], outputs = e["values"];
            const auto site = required_text(g, "id");
            check(equal(g["id"], e["id"]) && values.is_array() && values.size() == args.size() &&
                      outputs.is_array() && outputs.size() == 1, "Signed upstream case changes argument roles or result shape");
            try {
              for (std::size_t j = 0; j < values.size(); ++j) (void)encode(args.at(j).text(), values.at(j));
              (void)encode(result, outputs.at(0));
            } catch (const std::runtime_error &) { ++incompatible; continue; }
            ++checked;
            for (const auto &op : peers) {
              try {
                for (std::size_t j = 0; j < values.size(); ++j)
                  (void)encode(op["argument_types"].at(j).text(), values.at(j));
                (void)encode(op["result"].text(), outputs.at(0));
              } catch (const std::runtime_error &) { continue; }
              const auto oid = required_text(op, "id");
              const auto key = "duck." + oid + "." + sha256(source["canonical_id"].text() + "/" + site).substr(0, 16);
              if (!ids.insert(key).second) continue;
              cases.push(object({{"id", s(key)}, {"operation", s(oid)}, {"arguments", values}}));
              exposed = true;
              joined.push(object({{"id", s(key)}, {"operation", s(oid)}, {"expected", outputs.at(0)}, {"case", s(site)},
                 {"duckdb_declaration", source["canonical_id"]}, {"duckdb_roles", claim["argument_roles"]},
                 {"duckdb_argument_types", claim["input_types"]}, {"duckdb_result_type", claim["result_type"]},
                 {"postgres_argument_types", op["argument_types"]}, {"postgres_result_type", op["result"]},
                 {"width_projection", b(!equal(args, op["argument_types"]) || result != op["result"].text())},
                 {"input", batch["input"]}, {"result", batch["expected"]}, {"signed_case_join", batch["join"]}}));
            }
          }
        }
        verdict = exposed ? "original_engine_has_independent_peer_cases" : "no_shared_wire_values";
        dispositions.set("outside_pg_wire_scope", n(dispositions["outside_pg_wire_scope"].integer() + incompatible));
        dispositions.set("shared_duckdb_source_cases", n(dispositions["shared_duckdb_source_cases"].integer() + checked));
      }
    }
    dispositions.set(verdict, n(dispositions[verdict].integer() + 1));
  }
  check(cases.size() <= 4000 && joined.size() == cases.size(), "Signed upstream peer witnesses exceed the execution bound");
  return object({{"manifest", handoff["manifest"]}, {"source", manifest["source"]}, {"cases", cases},
      {"joined", joined}, {"dispositions", dispositions}, {"declarations", n(manifest["declarations"].size())}});
}

Json literal_witnesses(const Json &ref, const Json &scope, const Json &source, const ArchiveContents &signed_members) {
  const auto literal = document(ref);
  check(literal["schema"].text() == "unllm.pg-signed-literal-witnesses/1" &&
            literal["partition"].text() == "public" && literal["candidate_executions"].integer(-1) == 0 &&
            equal(literal["source"], source["archive"]["artifact"]) && literal["witnesses"].is_array() &&
            literal["witnesses"].size() <= 2048, "PostgreSQL literal witnesses cross their public signed source");
  const auto prefix = required_text(source, "archive_root") + "/";
  const auto operations = index(scope["operations"], "id");
  auto cases = Json::array(), joined = Json::array(), held = Json::array();
  Entries identities;
  std::set<std::string> conflicted, accepted;
  for (const auto &row : literal["witnesses"].items()) {
    const auto token = required_text(row, "id");
    check(is_pin(token), "Invalid signed literal case identity");
    const auto content = object({{"oid", row["oid"]}, {"arguments", row["arguments"]}, {"expected", row["expected"]},
        {"input_types", row["input_types"]}, {"output_type", row["output_type"]}});
    const auto [known, inserted] = identities.emplace(token, content);
    if (!inserted && !equal(known->second, content)) conflicted.insert(token);
  }
  std::map<std::string, std::vector<std::string>> lines;
  std::map<std::string, std::string> member_digests;
  const auto compact = [](std::string text) {
    const std::vector<std::pair<std::string,std::string>> entities{{"&lt;","<"},{"&gt;",">"},{"&amp;","&"},{"&quot;","\""}};
    for (const auto &[from, to] : entities)
      for (auto pos = text.find(from); pos != text.npos; pos = text.find(from, pos + to.size()))
        text.replace(pos, from.size(), to);
    std::erase_if(text, [](unsigned char ch) { return std::isspace(ch); });
    return text;
  };
  for (const auto &row : literal["witnesses"].items()) {
    const auto oid = required_text(row, "oid"), token = required_text(row, "id");
    check(operations.contains(oid), "Unknown PostgreSQL OID in signed literal case");
    if (conflicted.contains(token) || accepted.contains(token)) {
      held.push(object({{"id", s(token)}, {"oid", s(oid)}, {"origin", row["origin"]},
         {"status", s(conflicted.contains(token) ? "conflicting_literal_values" : "repeated_literal_input_and_expected")}}));
      continue;
    }
    const auto &op = operations.at(oid);
    if (op["status"].text() != "source_joined_original_engine") {
      held.push(object({{"id", s(token)}, {"oid", s(oid)}, {"status", op["status"]}}));
      continue;
    }
    const auto args = row["arguments"], origin = row["origin"];
    const auto member = prefix + required_text(origin, "member");
    if (!lines.contains(member)) {
      const auto &bytes = signed_members.at(member);
      member_digests.emplace(member, sha256(bytes));
      std::istringstream text(bytes);
      std::vector<std::string> content;
      for (std::string line; std::getline(text, line);) content.push_back(std::move(line));
      lines.emplace(member, std::move(content));
    }
    check(member_digests.at(member) == origin["sha256"].text(), "Signed PostgreSQL source witness member differs");
    const auto line = origin["line"].integer();
    const auto &content = lines.at(member);
    check(line > 0 && static_cast<std::size_t>(line) <= content.size(), "Signed PostgreSQL source witness location differs");
    const auto call = required_text(row, "call");
    const bool call_verified = row["dispatch"].text() == "operator" ?
      std::ranges::any_of(op["operators"].items(), [&](const Json &op) { return op["symbol"].text() == call; }) :
      op["function"].text() == call;
    try {
      check(equal(row["input_types"], op["argument_types"]) && equal(row["output_type"], op["result"]) &&
                args.is_array() && args.size() == op["argument_types"].size() && call_verified,
            "Signed literal argument order, types or overload unresolved");
      const auto raw = required_text(row, "raw_expression"), expected = required_text(row, "raw_expected");
      std::string window;
      const auto start = static_cast<std::size_t>(std::max<std::int64_t>(1, line - 2) - 1);
      for (std::size_t i = start; i < std::min(content.size(), start + 14); ++i) window += content[i] + "\n";
      const auto context = compact(window);
      check(context.find(compact(raw)) != context.npos && context.find(compact(expected)) != context.npos,
            "Signed literal expression or result is unresolved at the retained source range");
      for (std::size_t i = 0; i < args.size(); ++i) (void)encode(op["argument_types"].at(i).text(), args.at(i));
      (void)encode(op["result"].text(), row["expected"]);
      const auto id = "pgdoc." + oid + "." + token.substr(0, 20);
      cases.push(object({{"id", s(id)}, {"operation", s(oid)}, {"arguments", args}}));
      accepted.insert(token);
      joined.push(object({{"id", s(id)}, {"operation", s(oid)}, {"expected", row["expected"]}, {"origin", origin},
         {"source_witness_id", s(token)}, {"raw_expression", s(raw)}, {"raw_expected", s(expected)}}));
    } catch (const std::runtime_error &error) {
      held.push(object({{"id", s(token)}, {"oid", s(oid)}, {"status", s(error.what())}}));
    }
  }
  return object({{"manifest", ref}, {"cases", cases}, {"joined", joined}, {"held", held},
      {"declared", n(literal["witnesses"].size())}, {"distinct_declared", n(identities.size())}});
}
} // namespace v5::relational_reference::pg_cohort
