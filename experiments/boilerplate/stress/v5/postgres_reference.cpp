#include "relational_reference.h"
#include "original_pg_cohort.h"
#include <archive.h>
#include <archive_entry.h>
#include <libpq-fe.h>
#include <array>
#include <fstream>
#include <regex>
#include <unistd.h>

namespace v5::relational_reference {
namespace {
template<class Select, class Consume>
void archive_members(const fs::path &path, Select select, Consume consume) {
  const std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
  check(reader && archive_read_support_filter_all(reader.get()) == ARCHIVE_OK &&
            archive_read_support_format_tar(reader.get()) == ARCHIVE_OK &&
            archive_read_open_filename(reader.get(), path.c_str(), 65536) == ARCHIVE_OK,
        "Cannot open the signed PostgreSQL archive");
  archive_entry *entry = nullptr;
  std::set<std::string> seen;
  std::size_t total = 0;
  int status;
  while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
    std::string name = archive_entry_pathname(entry);
    if (name.starts_with("./")) name.erase(0, 2);
    if (!select(name) || archive_entry_filetype(entry) == AE_IFDIR) continue;
    const fs::path relative(name);
    const auto size = archive_entry_size(entry);
    check(!relative.empty() && !relative.has_root_path() && relative == relative.lexically_normal() &&
              std::none_of(relative.begin(), relative.end(), [](const fs::path &item) { return item == ".."; }) &&
              archive_entry_filetype(entry) == AE_IFREG && !archive_entry_hardlink(entry) &&
              seen.insert(name).second && size >= 0 && size <= 16 * 1024 * 1024 &&
              total + size <= 48 * 1024 * 1024, "Ambiguous or oversized PostgreSQL archive member");
    std::string bytes(size, '\0');
    std::size_t offset = 0;
    while (offset < bytes.size()) {
      const auto length = archive_read_data(reader.get(), bytes.data() + offset, bytes.size() - offset);
      check(length > 0, "Truncated PostgreSQL archive member");
      offset += length;
    }
    total += bytes.size();
    consume(name, bytes);
  }
  check(status == ARCHIVE_EOF, "Cannot complete signed PostgreSQL archive read");
}

std::size_t line_of(std::string_view bytes, std::size_t position) {
  return 1 + std::count(bytes.begin(), bytes.begin() + position, '\n');
}

Json projection(const Json &source, const Operations &operations, const fs::path &archive) {
  const auto prefix = required_text(source, "archive_root") + "/";
  const std::array<std::string, 3> paths{prefix + "src/include/catalog/pg_proc.dat",
      prefix + "src/include/catalog/pg_proc.h", prefix + "doc/src/sgml/func.sgml"};
  std::map<std::string, std::string> members;
  archive_members(archive, [&](const std::string &name) { return std::ranges::find(paths, name) != paths.end(); },
      [&](const std::string &name, const std::string &data) { members.emplace(name, data); });
  check(members.size() == paths.size(), "Signed catalog, defaults or reference documentation missing");
  const auto &catalog = members.at(paths[0]), &defaults = members.at(paths[1]), &docs = members.at(paths[2]);
  for (const auto *claim : {"prolang BKI_DEFAULT(internal)", "pronamespace BKI_DEFAULT(pg_catalog)",
      "proowner BKI_DEFAULT(POSTGRES)", "prokind BKI_DEFAULT(f)", "provolatile BKI_DEFAULT(i)",
      "proisstrict BKI_DEFAULT(t)", "proretset BKI_DEFAULT(f)", "prosecdef BKI_DEFAULT(f)", "provariadic BKI_DEFAULT(0)"})
    check(defaults.find(claim) != defaults.npos, "PostgreSQL catalog defaults differ from the reviewed scalar contract");

  using Fields = std::map<std::string, std::string>;
  struct Declaration { Fields fields; std::size_t line; };
  std::map<std::pair<std::string, std::string>, Declaration> by_signature;
  const std::regex field(R"field(([a-z][a-z0-9_]*)\s*=>\s*'((?:\\.|[^'\\])*)')field");
  std::size_t total = 0;
  for (auto pos = catalog.find("{ oid => "); pos != catalog.npos; pos = catalog.find("{ oid => ", pos + 1)) {
    const auto end = catalog.find("},", pos);
    check(end != catalog.npos && end - pos < 8192 && ++total <= 8192, "Malformed or oversized signed PostgreSQL catalog");
    const auto record = catalog.substr(pos, end - pos);
    Fields parsed;
    for (std::sregex_iterator it(record.begin(), record.end(), field), last; it != last; ++it)
      check(parsed.emplace((*it)[1].str(), (*it)[2].str()).second, "Repeated PostgreSQL catalog field");
    if (!parsed.contains("proname") || !parsed.contains("proargtypes")) continue;
    if (!std::ranges::any_of(operations, [&](const auto &operation) { return operation.second.function == parsed.at("proname"); })) continue;
    const auto key = std::pair{parsed.at("proname"), parsed.at("proargtypes")};
    check(by_signature.emplace(key, Declaration{std::move(parsed), line_of(catalog, pos)}).second,
          "Ambiguous PostgreSQL signed overload");
  }

  const auto catalog_sha = sha256(catalog), doc_sha = sha256(docs), defaults_sha = sha256(defaults);
  auto records = Json::array();
  for (const auto &[id, operation] : operations) {
    std::string signature;
    for (const auto &type : operation.types) signature += (signature.empty() ? "" : " ") + type;
    const auto found = by_signature.find({operation.function, signature});
    auto record = operation.descriptor;
    try {
      check(found != by_signature.end(), "No signed overload with these exact argument types");
      const auto &row = found->second.fields;
      for (const auto &[key, expected] : Fields{{"prolang", "internal"}, {"pronamespace", "pg_catalog"}, {"proowner", "POSTGRES"},
          {"prokind", "f"}, {"provolatile", "i"}, {"proisstrict", "t"}, {"proretset", "f"}, {"prosecdef", "f"},
          {"provariadic", "0"}, {"pronargdefaults", "0"}})
        check(!row.contains(key) || row.at(key) == expected, "PostgreSQL overload is outside the native immutable scalar profile");
      for (const auto *key : {"proconfig", "proacl", "proargmodes", "proallargtypes", "prosqlbody"})
        check(!row.contains(key), "PostgreSQL overload declares unsupported behavior");
      check(row.at("prorettype") == operation.result && std::regex_match(row.at("oid"), std::regex("[1-9][0-9]{0,8}")) &&
                std::regex_match(row.at("prosrc"), std::regex("[A-Za-z_][A-Za-z0-9_]*")), "Crossed signed PostgreSQL result or ABI");
      const auto section = docs.find("<sect1 id=\"" + operation.section + "\">");
      check(section != docs.npos, "Signed documentation section missing");
      const auto end = docs.find("</sect1>", section);
      const auto key = "<function>" + operation.function + "</function>";
      std::set<std::size_t> starts;
      auto signatures = Json::array();
      for (auto at = docs.find(key, section); at != docs.npos && at < end; at = docs.find(key, at + key.size())) {
        const auto start = docs.rfind("<row>", at);
        const auto signature_start = docs.rfind("<para role=\"func_signature\">", at);
        const auto signature_end = docs.rfind("</para>", at);
        const auto row_end = docs.rfind("</row>", at);
        if (start > section && start < at && start > row_end && signature_start > start && signature_start < at &&
            (signature_end == docs.npos || signature_end < signature_start)) {
          const auto end_para = docs.find("</para>", at);
          if (end_para != docs.npos && end_para - signature_start <= 2048 && starts.insert(start).second)
            signatures.push(object({{"line", n(line_of(docs, signature_start))},
                {"sgml", s(docs.substr(signature_start, end_para - signature_start))}}));
        }
      }
      check(!starts.empty(), "No signed documentation row identifies this operation");
      auto positions = Json::array();
      for (const auto at : starts) positions.push(n(line_of(docs, at)));
      record.set("catalog", object({{"member", s(paths[0])}, {"sha256", s(catalog_sha)}, {"line", n(found->second.line)},
          {"defaults_sha256", s(defaults_sha)}, {"oid", s(row.at("oid"))}, {"native_symbol", s(row.at("prosrc"))}}));
      record.set("documentation", object({{"member", s(paths[2])}, {"sha256", s(doc_sha)}, {"table_rows", positions},
          {"positional_signatures", signatures}}));
      record.set("status", s("documented_native_overload"));
    } catch (const std::exception &error) {
      record.set("status", s("reference_unresolved"));
      record.set("reason", s(error.what()));
    }
    records.push(record);
  }
  return object({{"catalog_declarations", n(total)}, {"operations", records}});
}

using Connection = std::unique_ptr<PGconn, decltype(&PQfinish)>;
using Result = std::unique_ptr<PGresult, decltype(&PQclear)>;

Result sql(PGconn *db, const std::string &command, const std::vector<const char *> &values = {}) {
  Result result(PQexecParams(db, command.c_str(), values.size(), nullptr, values.data(), nullptr, nullptr, 0), PQclear);
  check(static_cast<bool>(result), "PostgreSQL client failed to return a result");
  return result;
}

std::string cell(PGresult *result, int column) {
  return {PQgetvalue(result, 0, column), static_cast<std::size_t>(PQgetlength(result, 0, column))};
}

void command(PGconn *db, const std::string &query) {
  const auto result = sql(db, query);
  check(PQresultStatus(result.get()) == PGRES_COMMAND_OK, "PostgreSQL read-only setup: " + std::string(PQresultErrorMessage(result.get())));
}

Json observe(PGconn *db, const Json &op, const Json &arguments) {
  std::string expression = "SELECT pg_catalog.\"" + required_text(op, "function") + "\"(";
  std::vector<std::string> bytes;
  bytes.reserve(arguments.size());
  std::vector<const char *> values;
  const auto formal = op["arguments"];
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    if (i) expression += ", ";
    expression += "$" + std::to_string(i + 1) + "::pg_catalog." + formal.at(i)["type"].text();
    const auto raw = arguments.at(i)["value"];
    bytes.push_back(raw.text());
    values.push_back(raw.null() ? nullptr : bytes.back().c_str());
  }
  const auto result = sql(db, expression + ")", values);
  if (PQresultStatus(result.get()) == PGRES_FATAL_ERROR) {
    const char *state = PQresultErrorField(result.get(), PG_DIAG_SQLSTATE);
    check(state && std::string_view(state).size() == 5, "PostgreSQL witness lacks SQLSTATE");
    return object({{"status", s("error")}, {"sqlstate", s(state)}});
  }
  check(PQresultStatus(result.get()) == PGRES_TUPLES_OK && PQntuples(result.get()) == 1 &&
            PQnfields(result.get()) == 1, "PostgreSQL scalar assertion returned a non-scalar result");
  const auto type = required_text(op, "result");
  auto text = cell(result.get(), 0);
  if (type == "bool" && !PQgetisnull(result.get(), 0, 0)) {
    check(text == "t" || text == "f", "Unexpected PostgreSQL Boolean result");
    text = text == "t" ? "true" : "false";
  }
  const auto value = object({{"type", s(type)}, {"value", PQgetisnull(result.get(), 0, 0) ? Json{} : s(text)}});
  return object({{"status", s("value")}, {"value", normalize_value(value, type, required_text(op, "comparison"))}});
}
} // namespace

Json postgres(const Json &policy, const Operations &operations, const Json &cases, const fs::path &root, std::uint64_t seed) {
  const auto registry = document(policy["registry"]);
  Json source;
  for (const auto &project : registry["projects"].items())
    if (project["row"]["package"].text() == "postgresql" && project["status"].text() == "source_verified_adapter_unavailable") {
      check(source.null(), "Ambiguous signed PostgreSQL authority");
      source = project["source"];
    }
  check(registry["target_executions"].integer(-1) == 0 && source.is_object() &&
            source["release"]["package"].text() == "postgresql" && source["archive"]["algorithm"].text() == "b2",
        "Missing PostgreSQL release proof in the sealed registry");
  const auto signed_package = absolute_file(source["binary"]["artifact"]), archive = absolute_file(source["archive"]["artifact"]);
  const auto signature = absolute_file(source["signature"]), keyring = absolute_file(source["keyring"]), recipe = absolute_file(source["recipe"]["artifact"]);
  const auto signer = run({"/usr/bin/gpgv", "--keyring", keyring, "--status-fd", "1", signature, signed_package});
  check(signer.find("[GNUPG:] VALIDSIG " + required_text(source, "signer") + " ") != signer.npos,
        "PostgreSQL signature crosses the signed release identity");
  const auto checksum = run({"/usr/bin/b2sum", "--", archive}).substr(0, 128);
  check(checksum == source["archive"]["expected"].text() &&
            read_file(recipe).find("'" + checksum + "'") != std::string::npos,
        "PostgreSQL source archive crosses the packaging recipe");
  const auto runtime = root / "runtime", work = root / "workspace";
  fs::create_directory(runtime);
  fs::create_directory(work);
  fs::permissions(work, fs::perms::owner_all);
  auto runtime_files = Json::object();
  std::string build_info;
  const std::set<std::string> commands{"usr/bin/initdb", "usr/bin/postgres", "usr/bin/pg_ctl"};
  archive_members(signed_package, [&](const std::string &name) {
    return name == ".BUILDINFO" || commands.contains(name) ||
      name == "usr/lib/postgresql/plpgsql.so" || name == "usr/lib/postgresql/dict_snowball.so" ||
      (name.starts_with("usr/share/postgresql/") && (!name.starts_with("usr/share/postgresql/extension/") ||
       name.starts_with("usr/share/postgresql/extension/plpgsql")));
  }, [&](const std::string &name, const std::string &bytes) {
    if (name == ".BUILDINFO") { build_info = bytes; return; }
    const auto relative = name.substr(4);
    const auto output = runtime / relative;
    fs::create_directories(output.parent_path());
    save(output, bytes);
    if (commands.contains(name)) fs::permissions(output, fs::perms::owner_exec, fs::perm_options::add);
    runtime_files.set(relative, s(sha256(bytes)));
  });
  check(build_info.find("\npkgbuild_sha256sum = " + source["recipe"]["artifact"]["sha256"].text() + "\n") != build_info.npos &&
            runtime_files.contains("bin/postgres") && runtime_files.contains("share/postgresql/postgres.bki"),
        "PostgreSQL executable or recipe crossed its signed package");

  const bool broad = policy["schema"].text() == "unllm.original-pg-policy/1";
  Json signed_scope, inputs = cases, peers, literals;
  if (broad) {
    const auto inventory = document(policy["inventory"]);
    const auto prefix = required_text(source, "archive_root") + "/";
    std::set<std::string> wanted_src{prefix + "src/include/catalog/pg_proc.dat", prefix + "src/include/catalog/pg_proc.h",
        prefix + "src/include/catalog/pg_operator.dat", prefix + "src/include/catalog/pg_type.dat"};
    if (cases.null() && !policy["pg_literal_witnesses"].null())
      for (const auto &row : document(policy["pg_literal_witnesses"])["witnesses"].items())
        wanted_src.insert(prefix + required_text(row["origin"], "member"));
    std::set<std::string> wanted_bin;
    for (const auto &row : inventory["declarations"].items()) {
      if (row["disposition"].text() != "extracted_native_closure") continue;
      wanted_src.insert(prefix + required_text(row["materialization"], "source_member"));
      wanted_bin.insert(required_text(row["materialization"], "module"));
    }
    check(wanted_src.size() <= 96 && wanted_bin.size() <= 96, "PostgreSQL closure inventory exceeds the source archive bound");
    pg_cohort::ArchiveContents src, bin;
    archive_members(archive, [&](const auto &name) { return wanted_src.contains(name); },
        [&](const auto &name, const auto &bytes) { src.emplace(name, bytes); });
    archive_members(signed_package, [&](const auto &name) { return wanted_bin.contains(name); },
        [&](const auto &name, const auto &bytes) { bin.emplace(name, bytes); });
    signed_scope = pg_cohort::projection(policy, source, src, bin);
    inputs = pg_cohort::cases(signed_scope, cases, seed);
    if (cases.null() && !policy["duckdb_handoff"].null()) {
      peers = pg_cohort::duckdb_witnesses(policy["duckdb_handoff"], signed_scope);
      for (const auto &row : peers["cases"].items()) inputs.push(row);
      peers.erase("cases");
    }
    if (cases.null() && !policy["pg_literal_witnesses"].null()) {
      literals = pg_cohort::literal_witnesses(policy["pg_literal_witnesses"], signed_scope, source, src);
      for (const auto &row : literals["cases"].items()) inputs.push(row);
      literals.erase("cases");
    }
  } else signed_scope = projection(source, operations, archive);
  auto host = Json::object();
  std::map<std::string, fs::path> private_libs;
  for (const auto &path : {runtime / "bin/postgres", runtime / "bin/initdb", fs::canonical("/proc/self/exe")}) {
    std::istringstream dependencies(run({"/usr/bin/ldd", path}));
    for (std::string line; std::getline(dependencies, line);) {
      check(line.find("=> not found") == line.npos, "Missing host dependency: " + line);
      const auto slash = line.find('/'), end = line.find(' ', slash);
      if (slash == line.npos || end == line.npos) continue;
      const auto file = fs::canonical(line.substr(slash, end - slash));
      if (!host.contains(file.string()))
        host.set(file.string(), s(run({"/usr/bin/sha256sum", "--", file}).substr(0, 64)));
      if (!file.string().starts_with("/usr/")) {
        std::istringstream entry(line);
        std::string soname;
        entry >> soname;
        check(std::regex_match(soname, std::regex("[A-Za-z0-9_.+-]+")) &&
                  (!private_libs.contains(soname) || private_libs.at(soname) == file),
              "Ambiguous verifier host dependency");
        private_libs.emplace(soname, file);
      }
    }
  }
  store_json(root / "runtime-evidence.json", object({{"files", runtime_files}, {"host_dependencies", host}, {"binary", source["binary"]["artifact"]},
      {"signature", source["signature"]}, {"recipe", source["recipe"]["artifact"]}, {"source", source["archive"]["artifact"]}}));
  save(root / "passwd", "oracle:x:" + std::to_string(getuid()) + ":" + std::to_string(getgid()) + "::/tmp:/bin/sh\n");
  auto job = object({{"cases", inputs}, {"operations", signed_scope["operations"]}});
  if (broad) job.set("original_cohort", b(true));
  store_json(root / "worker-input.json", job);
  Args box{"/usr/bin/bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--clearenv", "--ro-bind", "/usr", "/usr",
      "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
      "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp", "--ro-bind", root / "passwd", "/etc/passwd",
      "--ro-bind", runtime, "/reference", "--ro-bind", fs::canonical("/proc/self/exe"), "/reference-checker",
      "--ro-bind", root / "worker-input.json", "/worker-input.json", "--bind", work, "/work",
      "--setenv", "LANG", "C", "--setenv", "LC_ALL", "C", "--setenv", "TZ", "UTC", "--setenv", "HOME", "/tmp",
      "--setenv", "PATH", "/reference/bin:/usr/bin", "--chdir", "/work", "--dir", "/checker-deps"};
  for (const auto &[soname, file] : private_libs)
    box.insert(box.end(), {"--ro-bind", file, "/checker-deps/" + soname});
  const Args worker{"--", "/usr/bin/prlimit", "--cpu=35:40", "--fsize=67108864:67108864", "--core=0", "--",
      "/lib64/ld-linux-x86-64.so.2", "--library-path", "/checker-deps:/usr/lib", "/reference-checker", "postgres-worker"};
  box.insert(box.end(), worker.begin(), worker.end());
  const auto process = Process(box, root, 5 * 1024 * 1024).finish(after_ms(60000));
  save(root / "worker.stderr", process.err);
  check(process.exit_code == 0, "Isolated PostgreSQL reference refused: " + process.err);
  const auto measured = Json::parse(process.out);
  if (broad) {
    const auto rows = Json::parse(read_file(work / "original-rows.json", 32 * 1024 * 1024));
    check(rows.is_array() && rows.size() == inputs.size() && equal(measured["rows"], n(rows.size())),
          "Original PostgreSQL response does not cover its requested row set");
    return object({{"schema", s("unllm.original-pg-reference/1")}, {"registry", policy["registry"]},
        {"inventory", policy["inventory"]}, {"source", source["archive"]["artifact"]}, {"postgresql", source["binary"]["artifact"]},
        {"datum_header", policy["datum_header"]}, {"runtime_files", runtime_files}, {"host_dependencies", host},
        {"scope", signed_scope}, {"rows", rows}, {"session", measured["session"]}, {"seed", s(std::to_string(seed))},
        {"duckdb_independent_witnesses", peers}, {"signed_pg_literal_witnesses", literals},
        {"provenance", s("original_signed_engine_fidelity")}, {"candidate_executions", n(0)}, {"qualification_credit", n(0)}});
  }
  return object({{"schema", s("unllm.postgresql-reference/1")}, {"registry", policy["registry"]},
      {"source", source["archive"]["artifact"]}, {"postgresql", source["binary"]["artifact"]},
      {"runtime_files", runtime_files}, {"host_dependencies", host}, {"catalog_declarations", signed_scope["catalog_declarations"]},
      {"operations", signed_scope["operations"]}, {"rows", measured["rows"]},
      {"session", measured["session"]}, {"candidate_executions", n(0)}, {"qualification_credit", n(0)}});
}

Json postgres_inside(const Json &input) {
  check(fs::current_path() == "/work" && fs::is_regular_file("/reference/bin/postgres") &&
            !fs::exists("/work/cluster"), "PostgreSQL worker requires a fresh isolated workspace");
  const auto init = Process({"/reference/bin/initdb", "-D", "/work/cluster", "--no-sync", "--encoding=UTF8",
      "--username=oracle_admin", "--auth-local=trust", "--auth-host=reject", "--locale=C"}, "/work").finish(after_ms(20000));
  save("/work/initdb.log", init.out + init.err);
  check(init.exit_code == 0, "Signed PostgreSQL initdb failed: " + init.err);
  fs::create_directory("/work/socket");
  fs::permissions("/work/socket", fs::perms::owner_all);
  const auto start = Process({"/reference/bin/pg_ctl", "-D", "/work/cluster", "-o",
      "-c listen_addresses= -c unix_socket_directories=/work/socket -c max_parallel_workers=0 -c shared_buffers=16MB "
      "-c fsync=off -c shared_preload_libraries= -c log_timezone=UTC -c auto_explain.log_min_duration=-1",
      "-l", "/work/postgresql.log", "-w", "-t", "12", "start"}, "/work").finish(after_ms(15000));
  check(start.exit_code == 0, "Signed PostgreSQL startup failed: " + start.err);
  const auto stop = [] {
    return Process({"/reference/bin/pg_ctl", "-D", "/work/cluster", "-m", "immediate", "-w", "stop"}, "/work").finish(after_ms(10000));
  };
  try {
    Connection db(PQconnectdb("host=/work/socket port=5432 dbname=postgres user=oracle_admin connect_timeout=4"), PQfinish);
    check(db && PQstatus(db.get()) == CONNECTION_OK, "Failed to join the private PostgreSQL socket");
    command(db.get(), "CREATE ROLE reference_reader NOLOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS");
    command(db.get(), "SET ROLE reference_reader");
    command(db.get(), "SET search_path TO pg_catalog");
    command(db.get(), "SET statement_timeout TO '500ms'");
    command(db.get(), "SET default_transaction_read_only TO on");
    command(db.get(), "SET time zone 'UTC'");
    command(db.get(), "SET lc_numeric TO 'C'");
    command(db.get(), "SET datestyle TO 'ISO, YMD'");
    command(db.get(), "SET jit TO off");
    const auto write_control = sql(db.get(), "CREATE TABLE public.reference_write_probe (n integer)");
    const char *write_state = PQresultErrorField(write_control.get(), PG_DIAG_SQLSTATE);
    check(PQresultStatus(write_control.get()) == PGRES_FATAL_ERROR && write_state && std::string_view(write_state) == "25006",
          "PostgreSQL read-only control did not reject a write");
    const auto settings = sql(db.get(), "SELECT current_setting('transaction_read_only'), current_setting('listen_addresses'), "
        "current_setting('server_encoding'), current_setting('timezone'), current_setting('lc_numeric'), "
        "current_setting('server_version_num'), current_user, current_setting('lc_messages')");
    check(PQresultStatus(settings.get()) == PGRES_TUPLES_OK && PQntuples(settings.get()) == 1 &&
              cell(settings.get(), 0) == "on" && cell(settings.get(), 1).empty() && cell(settings.get(), 2) == "UTF8" &&
              cell(settings.get(), 3) == "UTC" && cell(settings.get(), 4) == "C" && cell(settings.get(), 6) == "reference_reader",
        "PostgreSQL session did not retain read-only/network/locale isolation");
    const auto locale = sql(db.get(), "SELECT datcollate, datctype FROM pg_catalog.pg_database WHERE datname='postgres'");
    check(PQresultStatus(locale.get()) == PGRES_TUPLES_OK && PQntuples(locale.get()) == 1 &&
              cell(locale.get(), 0) == "C" && cell(locale.get(), 1) == "C", "PostgreSQL collation differs");
    const auto operations = index(input["operations"], "id");
    const bool broad = input["original_cohort"].flag();
    if (broad) {
      const auto round = sql(db.get(), "SELECT pg_catalog.round(2.5::pg_catalog.float8), pg_catalog.round(-2.5::pg_catalog.float8)");
      check(PQresultStatus(round.get()) == PGRES_TUPLES_OK && PQntuples(round.get()) == 1 &&
                cell(round.get(), 0) == "2" && cell(round.get(), 1) == "-2", "Original PostgreSQL floating rounding differs");
    }
    std::set<std::string> exercised;
    if (broad)
      for (const auto &row : input["cases"].items()) exercised.insert(required_text(row, "operation"));
    for (const auto &[id, op] : operations) {
      if (broad ? !exercised.contains(id) : op["status"].text() != "documented_native_overload") continue;
      check(!broad || op["status"].text() == "source_joined_original_engine", "Original PostgreSQL worker received an unadmitted OID");
      const auto oid = required_text(op["catalog"], "oid");
      const auto row = sql(db.get(), "SELECT p.proname,p.prosrc, " +
          std::string(broad ? "p.prorettype::text, " : "p.prorettype::regtype::text, ") + "p.proargtypes::text "
          "FROM pg_catalog.pg_proc p JOIN pg_catalog.pg_namespace ns ON p.pronamespace=ns.oid "
          "JOIN pg_catalog.pg_language l ON p.prolang=l.oid "
          "WHERE p.oid=$1::oid AND ns.nspname='pg_catalog' AND l.lanname='internal' AND p.provolatile='i' "
          "AND p.proisstrict AND p.prokind='f' AND NOT p.prosecdef AND NOT p.proretset AND p.provariadic=0 "
          "AND p.pronargdefaults=0 AND p.proconfig IS NULL", {oid.c_str()});
      const std::map<std::string, std::pair<std::string, std::string>> types{{"bool",{"boolean","16"}},
        {"int4",{"integer","23"}},{"int8",{"bigint","20"}},{"text",{"text","25"}},{"numeric",{"numeric","1700"}}};
      std::string signature;
      if (broad) {
        for (const auto &oid : op["catalog"]["parameter_oids"].items())
          signature += (signature.empty() ? "" : " ") + std::to_string(oid.integer());
      } else {
        for (const auto &arg : op["arguments"].items())
          signature += (signature.empty() ? "" : " ") + types.at(arg["type"].text()).second;
      }
      const auto result_type = broad ? std::to_string(op["catalog"]["result_oid"].integer()) : types.at(op["result"].text()).first;
      check(PQresultStatus(row.get()) == PGRES_TUPLES_OK && PQntuples(row.get()) == 1 &&
                cell(row.get(), 0) == op["function"].text() && cell(row.get(), 1) == op["catalog"]["native_symbol"].text() &&
                cell(row.get(), 2) == result_type && cell(row.get(), 3) == signature,
          "Running PostgreSQL overload crosses the signed declaration " + id);
    }
    auto rows = Json::array();
    for (auto row : input["cases"].items()) {
      const auto &op = operations.at(required_text(row, "operation"));
      auto outcome = broad ? pg_cohort::observe(db.get(), op, row["arguments"]) :
        op["status"].text() == "documented_native_overload" ? observe(db.get(), op, row["arguments"]) :
        object({{"status", s("unsupported")}, {"reason", op["reason"]}});
      row.set("outcome", outcome);
      rows.push(row);
    }
    const auto session = object({{"version_num", s(cell(settings.get(), 5))}, {"role", s(cell(settings.get(), 6))},
      {"encoding", s("UTF8")}, {"collation", s("C")}, {"timezone", s("UTC")}, {"lc_numeric", s("C")},
      {"network", s("disabled")}, {"rounding", s(broad ? "binary protocol with ties-to-even float8 round control" :
        "PostgreSQL exact numeric, no floating-point operations")},
      {"read_only", b(true)}, {"write_control_sqlstate", s(write_state)}});
    db.reset();
    check(stop().exit_code == 0, "Signed PostgreSQL shutdown failed");
    if (broad) store_json("/work/original-rows.json", rows);
    return object({{"rows", broad ? n(rows.size()) : rows}, {"session", session}});
  } catch (...) {
    (void)stop();
    throw;
  }
}
} // namespace v5::relational_reference
