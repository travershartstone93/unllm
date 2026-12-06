#include "original_pg_cohort.h"
#include <charconv>
#include <regex>
#include <sstream>

namespace v5::relational_reference::pg_cohort {
namespace {
using Fields = std::map<std::string, std::string>;
struct CatalogRow {
  std::size_t line;
  Fields fields;
  std::string get(const std::string &name, const std::string &fallback = "") const {
    const auto it = fields.find(name);
    return it == fields.end() ? fallback : it->second;
  }
};

std::map<std::string, CatalogRow> catalog_rows(const std::string &bytes) {
  static const std::regex field(R"rx(([a-z][a-z0-9_]*)\s*=>\s*'((?:\\.|[^'\\])*)')rx");
  std::map<std::string, CatalogRow> rows;
  std::size_t past = 0, line = 1;
  for (auto pos = bytes.find("{ oid => "); pos != bytes.npos; pos = bytes.find("{ oid => ", pos + 1)) {
    const auto end = bytes.find("},", pos);
    check(end != bytes.npos && end - pos < 8192, "Malformed catalog entry in the signed archive");
    line += std::count(bytes.begin() + past, bytes.begin() + pos, '\n');
    past = pos;
    CatalogRow row{line, {}};
    const auto text = bytes.substr(pos, end - pos);
    for (std::sregex_iterator it(text.begin(), text.end(), field), last; it != last; ++it)
      check(row.fields.emplace((*it)[1].str(), (*it)[2].str()).second, "Repeated signed catalog field");
    check(row.fields.contains("oid") && rows.emplace(row.get("oid"), std::move(row)).second && rows.size() <= 8192,
          "Ambiguous OID in the signed PostgreSQL catalog");
  }
  return rows;
}

Json strings(const std::string &list) {
  std::istringstream in(list);
  auto result = Json::array();
  for (std::string token; in >> token;) result.push(s(token));
  return result;
}

Json roles_for(const CatalogRow &entry, const Json &ops, std::size_t count) {
  auto roles = Json::array();
  const auto named = entry.get("proargnames");
  if (named.size() >= 2 && named.front() == '{' && named.back() == '}') {
    std::istringstream stream(named.substr(1, named.size() - 2));
    for (std::string role; std::getline(stream, role, ',');)
      roles.push(object({{"role", s(role)}, {"basis", s("signed_pg_proc_argument_name")}}));
  }
  if (roles.size() == count) return roles;
  roles = Json::array();
  for (std::size_t i = 0; i < count; ++i) {
    const auto role = ops.size() > 0 && count == 2 ? (i == 0 ? "left" : "right") :
        "argument_" + std::to_string(i + 1);
    roles.push(object({{"role", s(role)}, {"basis", s(ops.size() > 0 && count == 2 ? "signed_operator_operand" : "signed_catalog_position")}}));
  }
  return roles;
}

bool pure_module(const std::string &member) {
  static const std::set<std::string> allowed{"ascii.c", "bool.c", "cryptohashfuncs.c", "date.c", "encode.c",
      "float.c", "geo_ops.c", "int.c", "int8.c", "numeric.c", "oracle_compat.c", "quote.c",
      "timestamp.c", "uuid.c", "varbit.c", "varlena.c"};
  return member == "src/backend/utils/adt/" + fs::path(member).filename().string() &&
      allowed.contains(fs::path(member).filename().string());
}

bool ambient_dependency(const std::string &name) {
  static const std::regex context(
      "^(SPI_|fmgr_|regcomp|regexec|pg_reg|GetCurrent|GetUser|GetDatabase|OpenTransient|"
      "Relation|table_|heap_|AcceptInvalidation|ProcessUtility|SendFunctionCall|ReceiveFunctionCall|"
      "LookupFunc|LookupOper|OidInputFunctionCall|OidOutputFunctionCall|OidFunctionCall|"
      "OidReceiveFunctionCall|OidSendFunctionCall|pg_open|pg_read|pg_write|jsonpath|xml|"
      "lookup_rowtype|pg_global_prng|pg_strong_random|pg_get_random|pg_localtime|pg_tzset|"
      "gettimeofday|localtime|clock_gettime|getenv|dlopen|popen|system)");
  return std::regex_search(name, context);
}

std::string member_pin(const ArchiveContents &archive, const std::string &name) {
  const auto found = archive.find(name);
  check(found != archive.end(), "Missing exact member in the signed PostgreSQL archive: " + name);
  return sha256(found->second);
}

Json operation_types(const Json &row) {
  auto result = Json::array();
  for (const auto &type : row["argument_types"].items()) result.push(type);
  return result;
}

std::string sqlstate(PGresult *result) {
  const char *error = PQresultErrorField(result, PG_DIAG_SQLSTATE);
  check(error && std::string_view(error).size() == 5, "Original PostgreSQL refused without a SQLSTATE");
  return error;
}
} // namespace

Json projection(const Json &policy, const Json &source, const ArchiveContents &src, const ArchiveContents &bin) {
  const auto inventory = document(policy["inventory"]);
  check(inventory["schema"].text() == "unllm.pg-native-parts/1" && inventory["package"].text() == "postgresql" &&
            inventory["candidate_executions"].integer(-1) == 0 && inventory["declarations"].is_array() &&
            equal(inventory["source"], source), "Extracted PostgreSQL inventory crosses its signed release");
  const auto header = absolute_file(policy["datum_header"]);
  check(read_file(header, 128 * 1024).find("namespace pgfiles") != std::string::npos, "Unknown PostgreSQL datum profile");
  const auto prefix = required_text(source, "archive_root") + "/";
  const auto catalog_name = prefix + "src/include/catalog/pg_proc.dat", operator_name = prefix + "src/include/catalog/pg_operator.dat";
  const auto type_name = prefix + "src/include/catalog/pg_type.dat", defaults_name = prefix + "src/include/catalog/pg_proc.h";
  const auto &defaults = src.at(defaults_name);
  for (const auto *token : {"pronamespace BKI_DEFAULT(pg_catalog)", "proowner BKI_DEFAULT(POSTGRES)", "prolang BKI_DEFAULT(internal)",
      "prokind BKI_DEFAULT(f)", "prosecdef BKI_DEFAULT(f)", "proisstrict BKI_DEFAULT(t)", "proretset BKI_DEFAULT(f)",
      "provolatile BKI_DEFAULT(i)", "provariadic BKI_DEFAULT(0)"})
    check(defaults.find(token) != defaults.npos, "Original PostgreSQL purity defaults differ from the reviewed contract");
  const auto catalog_sha = member_pin(src, catalog_name), operators_sha = member_pin(src, operator_name), type_sha = member_pin(src, type_name);
  check(inventory["source_catalog_sha256"].text() == catalog_sha, "Extracted PostgreSQL inventory crosses pg_proc.dat");
  const auto signed_procs = catalog_rows(src.at(catalog_name)), signed_operators = catalog_rows(src.at(operator_name)),
             signed_types = catalog_rows(src.at(type_name));
  check(signed_procs.size() == inventory["declarations"].size(), "Extracted PostgreSQL declaration denominator differs");
  Entries services;
  if (!policy["materialization"].null()) {
    const auto native = document(policy["materialization"]);
    check(native["schema"].text() == "unllm.native-postgres-materialization/1" &&
              equal(native["census"], policy["inventory"]) && equal(native["source"], source) &&
              native["candidate_executions"].integer(-1) == 0 && native["qualification_credit"].integer(-1) == 0,
          "Linked PostgreSQL services cross source preparation authority");
    services = index(native["parts"], "oid");
    check(equal(native["eligible"], n(services.size())), "Linked PostgreSQL service count differs");
  }
  for (const auto &[type, oid] : types())
    check(signed_types.at(std::to_string(oid)).get("typname") == type, "Neutral PostgreSQL type crosses the signed OID table");
  auto operations = Json::array(), disposition = Json::object();
  std::map<std::string, std::string> checked_parts, verified_source, verified_module;
  std::set<std::string> seen;
  std::size_t extracted = 0, verified_services = 0;
  for (const auto &entry : inventory["declarations"].items()) {
    const auto id = required_text(entry, "oid"), producer_status = required_text(entry, "disposition");
    check(seen.insert(id).second && signed_procs.contains(id), "Unexpected or repeated extracted PostgreSQL OID");
    const auto &catalog = signed_procs.at(id);
    for (const auto *key : {"proname", "prosrc", "proargtypes", "prorettype"})
      check(entry[key].is_string() && entry[key].text() == catalog.get(key), "Extracted PostgreSQL signature differs from signed catalog");
    const auto function = catalog.get("proname"), result = catalog.get("prorettype");
    auto row = object({{"id", s(id)}, {"function", s(function)}, {"native_symbol", entry["prosrc"]},
      {"argument_types", strings(catalog.get("proargtypes"))}, {"result", s(result)}, {"producer_disposition", s(producer_status)}});
    std::string reason;
    if (producer_status != "extracted_native_closure") reason = producer_status;
    else {
      ++extracted;
      const auto closure = entry["materialization"], part = closure["part"];
      const auto member = required_text(closure, "source_member"), module = required_text(closure, "module");
      if (!verified_source.contains(member)) verified_source.emplace(member, member_pin(src, prefix + member));
      if (!verified_module.contains(module)) verified_module.emplace(module, member_pin(bin, module));
      check(verified_source.at(member) == closure["source_sha256"].text() && verified_module.at(module) == closure["module_sha256"].text(),
            "Extracted PostgreSQL closure crosses the signed source or bitcode module");
      const auto path = required_text(part, "path");
      if (!checked_parts.contains(path)) {
        (void)absolute_file(part);
        checked_parts.emplace(path, required_text(part, "sha256"));
      }
      check(checked_parts.at(path) == part["sha256"].text(), "A PostgreSQL part is listed with two pins");
      const auto service = services.find(id);
      if (service != services.end()) {
        const auto &linked = service->second;
        for (const auto *field : {"proname","prosrc","proargtypes","prorettype","line","materialization"})
          check(equal(linked[field], entry[field]), "Linked PostgreSQL service crosses the selected signed closure");
        check(linked["linkage"].text() == "signed_llvm_globaldce_strong_direct_reference" &&
                  is_pin(required_text(linked, "id")), "Linked PostgreSQL service lacks its direct native identity");
        (void)absolute_file(linked["service"]);
        ++verified_services;
        row.set("linked_service", object({{"id", linked["id"]}, {"service", linked["service"]},
             {"runtime", linked["runtime"]}, {"linkage", linked["linkage"]}}));
      }
      const auto args = row["argument_types"];
      const auto dependencies = closure["external_symbols"];
      check(dependencies.is_array() && equal(entry["args"], args) && entry["ops"].is_array(),
            "Extracted native PostgreSQL shape differs");
      const std::map<std::string, std::string> required{{"pronamespace","pg_catalog"},{"proowner","POSTGRES"},
        {"prolang","internal"},{"prokind","f"},{"prosecdef","f"},{"proisstrict","t"},{"proretset","f"},{"provolatile","i"},
        {"provariadic","0"},{"pronargdefaults","0"}};
      if (!types().contains(result) || args.size() < 1 || args.size() > 6 ||
          std::ranges::any_of(args.items(), [](const Json &type){ return !types().contains(type.text()); }))
        reason = "outside_pinned_pg_value_header";
      else if (!std::regex_match(function, std::regex("[a-z_][a-z0-9_]{0,62}")) || function.starts_with("pg_") ||
          std::ranges::any_of(required, [&](const auto &field) { return catalog.get(field.first, field.second) != field.second; }) ||
          catalog.fields.contains("proconfig") || catalog.fields.contains("proargmodes") || catalog.fields.contains("prosqlbody"))
        reason = "outside_immutable_strict_internal_scalar";
      else if (!pure_module(member) || std::ranges::any_of(dependencies.items(), [](const Json &symbol) {
          return !symbol.is_string() || ambient_dependency(symbol.text()); }))
        reason = "outside_local_data_effect_policy";
      auto ops = Json::array();
      for (const auto &op : entry["ops"].items()) {
        const auto &signed_op = signed_operators.at(required_text(op, "oid"));
        for (const auto *key : {"oprcode", "oprname", "oprleft", "oprright", "oprresult", "descr"})
          check(op[key].text() == signed_op.get(key), "Extracted PostgreSQL operator crosses its signed row");
        check(signed_op.get("oprcode") == catalog.get("prosrc") || signed_op.get("oprcode") == function,
              "Extracted PostgreSQL operator crosses its own function");
        ops.push(object({{"oid", op["oid"]}, {"symbol", op["oprname"]}, {"left", op["oprleft"]},
          {"right", op["oprright"]}, {"meaning", op["descr"]}, {"line", n(signed_op.line)}}));
      }
      const auto meaning = catalog.get("descr", "");
      if (reason.empty() && (meaning.empty() || meaning == "I/O") && ops.size() == 0) reason = "source_meaning_unresolved";
      auto parameters = Json::array();
      for (const auto &type : args.items())
        if (types().contains(type.text())) parameters.push(n(types().at(type.text())));
      row.set("catalog", object({{"oid", s(id)}, {"native_symbol", entry["prosrc"]}, {"line", n(catalog.line)},
          {"parameter_oids", parameters}, {"result_oid", types().contains(result) ? n(types().at(result)) : Json{}}}));
      row.set("signed_meaning", s(meaning));
      row.set("operators", ops);
      row.set("roles", roles_for(catalog, ops, args.size()));
      row.set("closure", closure);
    }
    const auto status = reason.empty() ? "source_joined_original_engine" : reason;
    row.set("status", s(status));
    disposition.set(status, n(disposition[status].integer() + 1));
    operations.push(row);
  }
  check(verified_services == services.size(), "A linked service did not join an extracted PostgreSQL declaration");
  return object({{"catalog_declarations", n(signed_procs.size())}, {"catalog_sha256", s(catalog_sha)},
      {"operators_sha256", s(operators_sha)}, {"types_sha256", s(type_sha)}, {"extracted", n(extracted)},
      {"linked_services", n(services.size())},
      {"distinct_bitcode_files_verified", n(checked_parts.size())}, {"dispositions", disposition}, {"operations", operations}});
}

Json cases(const Json &scope, const Json &fresh, std::uint64_t seed) {
  const auto operations = index(scope["operations"], "id");
  auto result = Json::array();
  if (!fresh.null()) {
    check(fresh.is_object() && fresh.size() == 2 && fresh["schema"].text() == "unllm.original-pg-inputs/1" &&
              fresh["rows"].is_array() && fresh["rows"].size() > 0 && fresh["rows"].size() <= 8192, "Invalid original PostgreSQL input cohort");
    std::set<std::string> ids;
    for (const auto &row : fresh["rows"].items()) {
      const auto oid = required_text(row, "operation"), id = required_text(row, "id");
      check(row.is_object() && row.size() == 3 && std::regex_match(id, std::regex("[A-Za-z0-9_.-]{1,96}")) &&
                ids.insert(id).second && operations.contains(oid) && operations.at(oid)["status"].text() == "source_joined_original_engine",
            "Crossed, unknown or refused original PostgreSQL operation or case");
      const auto args = row["arguments"], types = operations.at(oid)["argument_types"];
      check(args.is_array() && args.size() == types.size(), "Original PostgreSQL input arity differs");
      for (std::size_t i = 0; i < args.size(); ++i) (void)encode(types.at(i).text(), args.at(i));
      result.push(row);
    }
    return result;
  }
  std::map<std::string, std::vector<Json>> pools;
  for (const auto &[type, _] : types()) pools.emplace(type, domain_values(type).items());
  for (const auto &operation : scope["operations"].items()) {
    if (operation["status"].text() != "source_joined_original_engine") continue;
    const auto oid = required_text(operation, "id");
    const auto args = operation_types(operation);
    std::vector<const std::vector<Json> *> data;
    for (const auto &arg : args.items()) data.push_back(&pools.at(arg.text()));
    std::set<std::string> seen;
    const auto add = [&](const Json &values) {
      const auto token = canonical(values);
      if (seen.insert(token).second)
        result.push(object({{"id", s("pg." + oid + "." + sha256(token).substr(0, 16))},
          {"operation", s(oid)}, {"arguments", values}}));
    };
    const auto longest = std::ranges::max_element(data, {}, [](const auto *row) { return row->size(); });
    for (std::size_t i = 0; i < (*longest)->size(); ++i) {
      auto values = Json::array();
      for (const auto *pool : data) values.push(pool->at(i % pool->size()));
      add(values);
    }
    if (data.size() > 1) {
      for (std::size_t i = 0; i < 24; ++i) {
        auto values = Json::array();
        for (std::size_t column = 0; column < data.size(); ++column) {
          const auto &pool = *data[column];
          const auto offset = seed % pool.size();
          const auto position = i + (i / data.front()->size() + 1) * (column + 1) * (2 * column + 1) + offset;
          values.push(pool[position % pool.size()]);
        }
        add(values);
      }
    }
    for (std::size_t absent = 0; absent < data.size(); ++absent) {
      auto values = Json::array();
      for (std::size_t i = 0; i < data.size(); ++i) values.push(i == absent ? Json{} : data[i]->front());
      add(values);
    }
  }
  check(result.size() > 0 && result.size() <= 50000, "Generated PostgreSQL cohort exceeds its fixed execution bound");
  return result;
}

Json observe(PGconn *db, const Json &operation, const Json &arguments) {
  const auto types = operation["argument_types"], oid_values = operation["catalog"]["parameter_oids"];
  std::vector<Oid> oids;
  std::vector<std::string> bytes;
  std::vector<const char *> values;
  std::vector<int> lengths, formats(types.size(), 1);
  std::string query = "SELECT pg_catalog.\"" + required_text(operation, "function") + "\"(";
  bytes.reserve(types.size());
  for (std::size_t i = 0; i < types.size(); ++i) {
    if (i) query += ',';
    query += "$" + std::to_string(i + 1) + "::pg_catalog." + types.at(i).text();
    const auto value = arguments.at(i);
    bytes.push_back(encode(types.at(i).text(), value));
    oids.push_back(oid_values.at(i).integer());
    values.push_back(value.null() ? nullptr : bytes.back().data());
    lengths.push_back(bytes.back().size());
  }
  query += ')';
  std::unique_ptr<PGresult, decltype(&PQclear)> result(PQexecParams(db, query.c_str(), oids.size(), oids.data(), values.data(),
      lengths.data(), formats.data(), 1), PQclear);
  check(static_cast<bool>(result), "No result from original PostgreSQL server");
  if (PQresultStatus(result.get()) == PGRES_FATAL_ERROR)
    return object({{"status", s("error")}, {"sqlstate", s(sqlstate(result.get()))}});
  check(PQresultStatus(result.get()) == PGRES_TUPLES_OK && PQntuples(result.get()) == 1 && PQnfields(result.get()) == 1 &&
            PQftype(result.get(), 0) == operation["catalog"]["result_oid"].integer(), "Original PostgreSQL scalar output crosses its signed OID");
  if (PQgetisnull(result.get(), 0, 0)) return object({{"status", s("value")}, {"value", Json{}}});
  try {
    const std::string_view value(PQgetvalue(result.get(), 0, 0), PQgetlength(result.get(), 0, 0));
    return object({{"status", s("value")}, {"value", decode(operation["result"].text(), value)}});
  } catch (const std::runtime_error &error) {
    return object({{"status", s("result_outside_transport")}, {"reason", s(error.what())}});
  }
}
} // namespace v5::relational_reference::pg_cohort
