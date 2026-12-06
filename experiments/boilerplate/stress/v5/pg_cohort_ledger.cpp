#include "original_pg_cohort.h"
#include <QDate>
#include <sqlite3.h>
#include <optional>

namespace v5::relational_reference::pg_cohort {
namespace {
bool integer_type(const std::string &type) { return type == "int2" || type == "int4" || type == "int8"; }
bool floating_type(const std::string &type) { return type == "float4" || type == "float8"; }

std::string width_family(const std::string &type) {
  return integer_type(type) ? "signed_integer" : floating_type(type) ? "binary_float" : type;
}

bool shared_domain(const Json &operation, const Json &arguments) {
  const auto types = operation["argument_types"];
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const auto value = arguments.at(i);
    if (integer_type(types.at(i).text()) && value.is_integer() && (value.integer() < -127 || value.integer() > 127)) return false;
  }
  return true;
}

Json type_signature(const Json &operation, bool collapse_widths) {
  auto result = Json::array();
  for (const auto &type : operation["argument_types"].items())
    result.push(s(collapse_widths ? width_family(type.text()) : type.text()));
  result.push(s(collapse_widths ? width_family(operation["result"].text()) : operation["result"].text()));
  return result;
}

Json envelope(bool result, const Json &rows) {
  return object({{"schema", s(result ? "unllm.standard-results/1" : "unllm.standard-arguments/1")}, {"rows", rows}});
}

Json exact_pin(const fs::path &path) {
  return object({{"path", s(path.generic_string())}, {"sha256", s(binding_admission::file_pin(path))}});
}

bool same_wire_value(const std::string &type, const Json &left, const Json &right) {
  if (left.null() || right.null()) return left.null() && right.null();
  if (equal(left, right)) return true;
  try { return encode(type, left) == encode(type, right); }
  catch (const std::runtime_error &) { return false; }
}

std::optional<Json> signed_operator_model(const Json &operation, const Json &args) {
  if (args.size() != 2 || args.at(0).null() || args.at(1).null()) return {};
  const auto types = operation["argument_types"];
  const auto left = types.at(0).text(), right = types.at(1).text(), result = operation["result"].text();
  const auto a = args.at(0), z = args.at(1);
  for (const auto &op : operation["operators"].items()) {
    const auto symbol = op["symbol"].text(), meaning = op["meaning"].text();
    if (left == "date" && (symbol == "+" || symbol == "-") &&
        (meaning == "add" || meaning == "subtract")) {
      const auto date = [](const Json &value) { return QDate::fromString(QString::fromStdString(value["date"].text()), Qt::ISODate); };
      if (integer_type(right) && result == "date") {
        const auto offset = z.integer() * (symbol == "+" ? 1 : -1);
        const auto value = date(a).addDays(offset);
        if (value.isValid() && value.year() > 0 && value.year() < 10000)
          return object({{"date", s(value.toString(Qt::ISODate).toStdString())}});
      }
      if (right == "date" && symbol == "-" && integer_type(result)) return Json::number(date(z).daysTo(date(a)));
    }
    if (left == "point" && right == "point" && result == "point" &&
        ((symbol == "+" && meaning == "add points (translate)") ||
         (symbol == "-" && meaning == "subtract points (translate)"))) {
      auto coords = Json::array();
      for (std::size_t axis = 0; axis < 2; ++axis)
        coords.push(Json::real(a["point"].at(axis).real() + (symbol == "+" ? 1 : -1) * z["point"].at(axis).real()));
      return object({{"point", coords}});
    }
    if (left == "box" && right == "box" && result == "bool" &&
        ((symbol == "&&" && meaning == "overlaps") || (symbol == "@>" && meaning == "contains") ||
         (symbol == "<@" && meaning == "is contained by"))) {
      bool valid = true;
      for (std::size_t axis = 0; axis < 2; ++axis) {
        const auto limits = [&](const Json &box) {
          const auto u = box["box"].at(0).at(axis).real(), v = box["box"].at(1).at(axis).real();
          return std::pair{std::min(u, v), std::max(u, v)};
        };
        const auto [alo, ahi] = limits(a);
        const auto [zlo, zhi] = limits(z);
        if (symbol == "&&") valid &= alo <= zhi && zlo <= ahi;
        else if (symbol == "@>") valid &= alo <= zlo && ahi >= zhi;
        else valid &= zlo <= alo && zhi >= ahi;
      }
      return b(valid);
    }
    if (left == "circle" && right == "circle" && result == "bool" && symbol == "&&" && meaning == "overlaps") {
      const auto dx = a["circle"].at(0).at(0).real() - z["circle"].at(0).at(0).real();
      const auto dy = a["circle"].at(0).at(1).real() - z["circle"].at(0).at(1).real();
      const auto bound = a["circle"].at(1).real() + z["circle"].at(1).real();
      return b(dx * dx + dy * dy <= bound * bound);
    }
  }
  return {};
}

Json positive_files(const fs::path &dir, const Json &inputs, const Json &outputs) {
  auto batches = Json::array();
  auto in = Json::array(), out = Json::array();
  const auto flush = [&] {
    if (in.size() == 0) return;
    const auto stem = "positive-" + std::to_string(batches.size());
    const auto input = dir / (stem + "-input.json"), expected = dir / (stem + "-expected.json");
    store_json(input, envelope(false, in));
    store_json(expected, envelope(true, out));
    batches.push(object({{"input", exact_pin(input)}, {"expected", exact_pin(expected)},
        {"observations", n(in.size())}, {"origin", s("original_signed_engine_fidelity")}}));
    in = Json::array();
    out = Json::array();
  };
  std::size_t size = 128;
  for (std::size_t i = 0; i < inputs.size(); ++i) {
    const auto bytes = canonical(inputs.at(i)).size() + 1;
    check(bytes + 128 <= 65536, "Original PostgreSQL row exceeds the pinned input ABI");
    if (size + bytes > 65536 || in.size() >= 64) {
      flush();
      size = 128;
    }
    in.push(inputs.at(i));
    out.push(outputs.at(i));
    size += bytes;
  }
  flush();
  return batches;
}

std::string sqlite_operator(const Json &operation) {
  const auto arity = operation["argument_types"].size();
  const auto result_type = operation["result"].text();
  if (!integer_type(result_type) && result_type != "bool" && result_type != "text") return {};
  for (const auto &type : operation["argument_types"].items())
    if (!integer_type(type.text()) && type.text() != "bool" && type.text() != "text") return {};
  static const std::set<std::string> numeric{"+", "-", "*", "/", "%", "&", "|"};
  static const std::set<std::string> comparisons{"<", "<=", ">", ">=", "=", "<>"};
  for (const auto &row : operation["operators"].items()) {
    const auto op = row["symbol"].text();
    if (arity == 1 && op == "@" && integer_type(result_type)) return "abs(?1)";
    if (arity == 1 && (op == "+" || op == "-") && integer_type(result_type)) return op + "?1";
    if (arity != 2) continue;
    if (comparisons.contains(op) && result_type == "bool" &&
        width_family(operation["argument_types"].at(0).text()) == width_family(operation["argument_types"].at(1).text()))
      return "?1 " + op + " ?2";
    if (numeric.contains(op) && integer_type(result_type) && std::ranges::all_of(operation["argument_types"].items(),
        [](const Json &type) { return integer_type(type.text()); })) return "?1 " + op + " ?2";
    if (op == "||" && result_type == "text" && equal(operation["argument_types"], Json::parse("[\"text\",\"text\"]")))
      return "?1 || ?2";
  }
  return {};
}

Json sqlite_compare(sqlite3 *db, const Json &operation, const std::vector<Json> &rows, Json &examples) {
  const auto expression = sqlite_operator(operation);
  if (expression.empty()) return object({{"status", s("no_independent_sqlite_projection")}, {"compared", n(0)}});
  sqlite3_stmt *statement = nullptr;
  const auto prepared = sqlite3_prepare_v2(db, ("SELECT " + expression).c_str(), -1, &statement, nullptr);
  const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(statement, sqlite3_finalize);
  check(prepared == SQLITE_OK && sqlite3_stmt_readonly(statement), "Independent SQLite scalar preparation failed");
  std::size_t compared = 0, matched = 0, excluded = 0;
  std::set<std::string> distinct;
  const auto type = operation["result"].text();
  for (const auto &row : rows) {
    const auto expected = row["outcome"];
    if (expected["status"].text() != "value" || !shared_domain(operation, row["arguments"])) { ++excluded; continue; }
    sqlite3_reset(statement);
    sqlite3_clear_bindings(statement);
    int column = 1;
    for (const auto &value : row["arguments"].items()) {
      int status;
      if (value.null()) status = sqlite3_bind_null(statement, column);
      else if (value.is_string()) {
        const auto value_string = value.text();
        status = sqlite3_bind_text(statement, column, value_string.data(), value_string.size(), SQLITE_TRANSIENT);
      } else status = sqlite3_bind_int64(statement, column, value.is_boolean() ? value.flag() : value.integer());
      check(status == SQLITE_OK, "SQLite could not bind independent scalar input");
      ++column;
    }
    check(sqlite3_step(statement) == SQLITE_ROW, "SQLite did not evaluate an independent scalar");
    const auto storage = sqlite3_column_type(statement, 0);
    Json actual;
    if (storage == SQLITE_INTEGER && (integer_type(type) || type == "bool")) {
      const auto value = sqlite3_column_int64(statement, 0);
      if ((type == "int2" && (value < INT16_MIN || value > INT16_MAX)) ||
          (type == "int4" && (value < INT32_MIN || value > INT32_MAX))) { ++excluded; continue; }
      actual = type == "bool" ? b(value != 0) : Json::number(value);
    } else if (storage == SQLITE_TEXT && type == "text") {
      actual = s(std::string(reinterpret_cast<const char *>(sqlite3_column_text(statement, 0)), sqlite3_column_bytes(statement, 0)));
    } else if (storage != SQLITE_NULL) { ++excluded; continue; }
    ++compared;
    const bool match = equal(actual, expected["value"]);
    if (match) {
      ++matched;
      if (!actual.null()) distinct.insert(canonical(actual));
    } else {
      examples.push(object({{"engine", s("SQLite")}, {"case", row["id"]}, {"arguments", row["arguments"]},
        {"postgresql", expected["value"]}, {"sqlite", actual}}));
    }
  }
  const auto status = compared != matched ? "counterexample" : distinct.size() >= 2 ?
      "bounded_independent_agreement" : "insufficient_independent_discrimination";
  return object({{"status", s(status)}, {"compared", n(compared)}, {"matched", n(matched)},
      {"outside_common_domain", n(excluded)}, {"distinct_matching_results", n(distinct.size())},
      {"sqlite_version", s(sqlite3_libversion())}, {"sqlite_source_id", s(sqlite3_sourceid())}});
}
} // namespace

void write_ledger(const Json &reference, const Json &policy, const fs::path &root) {
  const auto scope = reference["scope"];
  const auto operations = index(scope["operations"], "id");
  std::map<std::string, std::vector<Json>> observations;
  for (const auto &row : reference["rows"].items()) observations[required_text(row, "operation")].push_back(row);
  std::map<std::string, Entries> upstream, signed_literals;
  for (const auto &witness : reference["duckdb_independent_witnesses"]["joined"].items())
    check(upstream[required_text(witness, "operation")].emplace(required_text(witness, "id"), witness).second,
          "Duplicate joined DuckDB case in original PostgreSQL receipt");
  for (const auto &witness : reference["signed_pg_literal_witnesses"]["joined"].items())
    check(signed_literals[required_text(witness, "operation")].emplace(required_text(witness, "id"), witness).second,
          "Duplicate joined PostgreSQL signed literal case");
  std::set<std::string> previous_oids;
  std::set<std::string> prior_development;
  if (!policy["prior_development"].null()) {
    const auto previous = document(policy["prior_development"]);
    check(previous["schema"].text() == "unllm.pg-document-development/1" && previous["qualified"].integer(-1) == 0 &&
              previous["results"].is_array(),
          "PostgreSQL development control has unrecognized scope");
    for (const auto &row : previous["results"].items()) {
      const auto oid = required_text(row, "oid");
      const auto &operation = operations.at(oid);
      check(equal(row["id"], operation["linked_service"]["id"]), "Development result crosses its exact PostgreSQL service");
      prior_development.insert(oid);
    }
  }
  std::map<std::string, Json> prior_gmp;
  if (!policy["prior_reference"].null()) {
    const auto previous = document(policy["prior_reference"]);
    check(previous["schema"].text() == "unllm.postgresql-reference/1" && equal(previous["source"], reference["source"]),
          "Historical PostgreSQL reference crosses the original source");
    auto by_name = index(previous["operations"], "id");
    for (const auto &[_, row] : by_name)
      if (row["status"].text() == "documented_native_overload") previous_oids.insert(required_text(row["catalog"], "oid"));
    if (!policy["prior_gmp_overlap"].null()) {
      const auto earlier = document(policy["prior_gmp_overlap"]);
      check(earlier["schema"].text() == "unllm.relational-cross-engine-review/1" &&
                equal(earlier["observed_provenance"]["catalog_sha256"], policy["baseline"]["sha256"]) &&
                earlier["observed_provenance"]["name"].text() == "gmp", "Archived overlap proof crosses the prior catalog");
      for (const auto &row : earlier["operations"].items()) {
        if (row["disposition"].text() != "bounded_agreement_review") continue;
        const auto &old = by_name.at(required_text(row, "operation"));
        prior_gmp.emplace(required_text(old["catalog"], "oid"), row);
      }
    }
  }
  std::map<std::string, std::string> exact_closures, same_grid;
  std::map<std::string, std::string> exact_for, grid_for;
  for (const auto &[id, rows] : observations) {
    const auto &operation = operations.at(id);
    const auto key = operation["closure"]["part"]["sha256"].text() + "/" + canonical(type_signature(operation, false));
    auto [ref, inserted] = exact_closures.emplace(key, id);
    if (!inserted) exact_for.emplace(id, ref->second);
    auto trace = Json::object();
    std::set<std::string> values;
    for (const auto &row : rows) {
      const auto args = row["arguments"], got = row["outcome"];
      if (row["id"].text().starts_with("duck.") || row["id"].text().starts_with("pgdoc.") || !shared_domain(operation, args)) continue;
      trace.set(canonical(args), got);
      if (got["status"].text() == "value" && !got["value"].null()) values.insert(canonical(got["value"]));
    }
    if (values.size() < 2 || trace.size() < 3) continue;
    const auto profile = canonical(type_signature(operation, true)) + "/" + digest(trace);
    auto [prior, unique] = same_grid.emplace(profile, id);
    if (!unique) grid_for.emplace(id, prior->second);
  }
  sqlite3 *handle = nullptr;
  const auto opened = sqlite3_open_v2(":memory:", &handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
  const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> sqlite(handle, sqlite3_close);
  check(opened == SQLITE_OK && sqlite3_exec(handle, "PRAGMA query_only=ON", nullptr, nullptr, nullptr) == SQLITE_OK,
        "Cannot open independent SQLite reference");
  auto ledger = Json::array(), dispositions = Json::object(), independent = Json::object();
  std::size_t covered = 0, positives = 0, sql_errors = 0, transport = 0, upstream_checked = 0, upstream_matched = 0;
  std::size_t literal_checked = 0, literal_matched = 0, services_exercised = 0, model_checked = 0, model_matched = 0, model_profiles = 0;
  std::map<std::string, std::size_t> by_result, by_parameter;
  fs::create_directory(root / "files");
  for (const auto &operation : scope["operations"].items()) {
    const auto id = required_text(operation, "id");
    const auto found = observations.find(id);
    auto receipt = object({{"oid", s(id)}, {"function", operation["function"]}, {"native_symbol", operation["native_symbol"]},
      {"argument_types", operation["argument_types"]}, {"result", operation["result"]}, {"source_disposition", operation["status"]}});
    std::string status = operation["status"].text();
    if (found != observations.end()) {
      ++covered;
      ++by_result[operation["result"].text()];
      for (const auto &type : operation["argument_types"].items()) ++by_parameter[type.text()];
      const auto &rows = found->second;
      receipt.set("catalog", operation["catalog"]);
      receipt.set("signed_meaning", operation["signed_meaning"]);
      receipt.set("operators", operation["operators"]);
      receipt.set("roles", operation["roles"]);
      receipt.set("closure", operation["closure"]);
      if (!operation["linked_service"].null()) {
        receipt.set("linked_service", operation["linked_service"]);
        ++services_exercised;
      }
      auto good = Json::array(), expected = Json::array(), errors = Json::array(), examples = Json::array();
      auto duck_matches = Json::array(), literal_matches = Json::array(), model_cases = Json::array();
      std::set<std::string> distinct_duck, distinct_model;
      std::size_t agree = 0, agree_literal = 0, agree_model = 0;
      std::set<std::string> values;
      for (const auto &row : rows) {
        const auto out = row["outcome"];
        if (const auto model = signed_operator_model(operation, row["arguments"])) {
          const auto matched = out["status"].text() == "value" &&
            same_wire_value(operation["result"].text(), out["value"], *model);
          model_cases.push(object({{"id", row["id"]}, {"arguments", row["arguments"]}, {"expected", *model},
              {"actual", out}, {"matched", b(matched)}}));
          if (matched) {
            ++agree_model;
            distinct_model.insert(canonical(*model));
          }
        }
        const auto peer = upstream[id].find(row["id"].text());
        const auto literal = signed_literals[id].find(row["id"].text());
        if (peer != upstream[id].end()) {
          const auto want = peer->second["expected"];
          const bool matches = out["status"].text() == "value" &&
              same_wire_value(operation["result"].text(), out["value"], want);
          duck_matches.push(object({{"case", peer->second}, {"actual", out}, {"matched", b(matches)}}));
          if (matches) {
            ++agree;
            if (!want.null()) distinct_duck.insert(canonical(want));
          }
        }
        if (literal != signed_literals[id].end()) {
          const bool matches = out["status"].text() == "value" &&
              same_wire_value(operation["result"].text(), out["value"], literal->second["expected"]);
          literal_matches.push(object({{"case", literal->second}, {"actual", out}, {"matched", b(matches)}}));
          if (matches) ++agree_literal;
        }
        if (out["status"].text() != "value") {
          errors.push(row);
          if (out["status"].text() == "error") ++sql_errors;
          else ++transport;
          continue;
        }
        auto outputs = Json::array();
        outputs.push(out["value"]);
        good.push(object({{"id", row["id"]}, {"arguments", row["arguments"]}}));
        expected.push(object({{"id", row["id"]}, {"values", outputs}}));
        if (!out["value"].null()) values.insert(canonical(out["value"]));
      }
      positives += good.size();
      const auto d = root / "files" / id;
      fs::create_directory(d);
      auto files = Json::object();
      if (good.size() > 0) files.set("positive_files", positive_files(d, good, expected));
      if (errors.size() > 0) {
        store_json(d / "original-errors.json", errors);
        files.set("original_errors", exact_pin(d / "original-errors.json"));
      }
      auto rejected = Json::array(), wrong = Json::array();
      wrong.push(object({{"unsupported_pg_tag", s("refusal-control")}}));
      for (std::size_t i = 1; i < operation["argument_types"].size(); ++i) wrong.push(Json{});
      rejected.push(object({{"id", s("invalid-datum")}, {"arguments", wrong}}));
      store_json(d / "invalid-input.json", envelope(false, rejected));
      files.set("input_refusal", object({{"input", exact_pin(d / "invalid-input.json")},
          {"expected", s("nonzero_exit_preserve_present_or_absent_destination")},
          {"origin", s("pinned_datum_header_contract")}}));
      receipt.set("files", files);
      receipt.set("distinct_nonnull_results", n(values.size()));
      const auto oracle = sqlite_compare(handle, operation, rows, examples);
      receipt.set("independent_sqlite", oracle);
      receipt.set("independent_counterexamples", examples);
      const auto sqlite_status = oracle["status"].text();
      independent.set(sqlite_status, n(independent[sqlite_status].integer() + 1));
      const bool duck_conflict = agree != duck_matches.size();
      if (duck_matches.size() > 0) {
        receipt.set("independent_duckdb", object({{"compared", n(duck_matches.size())}, {"matched", n(agree)},
            {"distinct_matching_results", n(distinct_duck.size())}, {"rows", duck_matches},
            {"origin", s("signed_upstream_expected_values")}}));
        upstream_checked += duck_matches.size();
        upstream_matched += agree;
      }
      if (literal_matches.size() > 0) {
        receipt.set("signed_postgresql_literals", object({{"compared", n(literal_matches.size())}, {"matched", n(agree_literal)},
           {"rows", literal_matches}, {"origin", s("same_release_signed_literal_assertions")}}));
        literal_checked += literal_matches.size();
        literal_matched += agree_literal;
      }
      const auto model_disagrees = agree_model != model_cases.size();
      if (model_cases.size() > 0) {
        const auto model_status = model_disagrees ? "counterexample" : distinct_model.size() >= 2 ?
            "bounded_independent_model_agreement" : "insufficient_independent_discrimination";
        receipt.set("independent_model", object({{"compared", n(model_cases.size())}, {"matched", n(agree_model)},
          {"distinct_matching_results", n(distinct_model.size())}, {"status", s(model_status)}, {"rows", model_cases},
          {"origin", s("independent_gregorian_or_euclidean_operator_model")}}));
        model_checked += model_cases.size();
        model_matched += agree_model;
        ++model_profiles;
      }
      if (prior_gmp.contains(id)) receipt.set("archived_gmp_overlap", prior_gmp.at(id));
      if (exact_for.contains(id)) {
        status = "same_extracted_behavior_alias";
        receipt.set("overlap_with_oid", s(exact_for.at(id)));
      } else if (prior_development.contains(id)) status = "retained_development_profile";
      else if (previous_oids.contains(id)) status = "retained_previous_reference";
      else if (values.size() < 2) status = "weak_output_variation";
      else if (grid_for.contains(id)) {
        const auto &other = operations.at(grid_for.at(id));
        const auto same_types = equal(type_signature(other, false), type_signature(operation, false));
        status = same_types ? "ambiguous_same_bounded_behavior" : "width_only_or_shared_bounded_behavior";
        receipt.set("overlap_with_oid", s(grid_for.at(id)));
      } else if (sqlite_status == "counterexample" || duck_conflict || model_disagrees) status = "independent_semantics_differ";
      else if (agree_literal != literal_matches.size()) status = "signed_literal_value_differs";
      else if (sqlite_status == "bounded_independent_agreement" || distinct_duck.size() >= 2) status = "independent_overlap_review";
      else if (distinct_model.size() >= 2) status = "independent_model_agreement_pending_candidate";
      else status = "original_engine_only_pending_independent_semantics";
    } else if (status == "source_joined_original_engine") status = "requested_cohort_did_not_exercise";
    dispositions.set(status, n(dispositions[status].integer() + 1));
    receipt.set("disposition", s(status));
    ledger.push(receipt);
  }
  auto count_types = [](const auto &counts) {
    auto result = Json::object();
    for (const auto &[type, count] : counts) result.set(type, n(count));
    return result;
  };
  const auto baseline = policy["baseline"];
  if (!baseline.null()) (void)open_catalog(baseline);
  store_json(root / "ledger.json", object({{"schema", s("unllm.original-pg-cohort-ledger/1")},
      {"scope", object({{"inventory", reference["inventory"]}, {"source", reference["source"]}, {"postgresql", reference["postgresql"]},
        {"datum_header", reference["datum_header"]}, {"original_engine", reference["session"]}, {"baseline", baseline},
        {"prior_reference", policy["prior_reference"]}, {"prior_gmp_overlap", policy["prior_gmp_overlap"]},
        {"duckdb_handoff", policy["duckdb_handoff"]}, {"materialization", policy["materialization"]},
        {"prior_development", policy["prior_development"]}, {"seed", reference["seed"]}})},
      {"catalog_declarations", scope["catalog_declarations"]}, {"extracted", scope["extracted"]},
      {"verified_bitcode_files", scope["distinct_bitcode_files_verified"]}, {"probed_overloads", n(covered)},
      {"linked_services", scope["linked_services"]}, {"linked_services_exercised_in_original_engine", n(services_exercised)},
      {"original_engine_rows", n(reference["rows"].size())}, {"positive_cells", n(positives)}, {"source_sql_errors", n(sql_errors)},
      {"outside_result_transport", n(transport)}, {"by_result_type", count_types(by_result)}, {"by_argument_type", count_types(by_parameter)},
      {"dispositions", dispositions}, {"independent_sqlite", independent},
      {"independent_model", object({{"profiles", n(model_profiles)}, {"compared", n(model_checked)}, {"matched", n(model_matched)}})},
      {"independent_duckdb", object({{"compared", n(upstream_checked)}, {"matched", n(upstream_matched)},
        {"transcript", reference["duckdb_independent_witnesses"]["manifest"]},
        {"source_dispositions", reference["duckdb_independent_witnesses"]["dispositions"]}})},
      {"signed_postgresql_literals", object({{"compared", n(literal_checked)}, {"matched", n(literal_matched)},
        {"manifest", reference["signed_pg_literal_witnesses"]["manifest"]},
        {"held", reference["signed_pg_literal_witnesses"]["held"]},
        {"declared", reference["signed_pg_literal_witnesses"]["declared"]}})}, {"rows", ledger},
      {"candidate_executions", n(0)}, {"qualification_credit", n(0)}}));
}
} // namespace v5::relational_reference::pg_cohort
