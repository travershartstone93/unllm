#include "package_record.h"
#include "pinned_database.h"
#include "transfer_support.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace {
using namespace v5;
using Rows = std::vector<Args>;

std::string pin(const fs::path &path) { return sha256(read_file(path, 64 * 1024 * 1024)); }

fs::path member(const fs::path &root, const fs::path &name) {
  check(!name.empty() && !name.is_absolute() && name.lexically_normal() == name &&
            *name.begin() != "..", "Invalid relative asset: " + name.string());
  const auto path = root / name;
  check(fs::is_regular_file(fs::symlink_status(path)) && fs::canonical(path) == path,
        "Missing or redirected legacy asset: " + path.string());
  return path;
}

Json read_json(const fs::path &path) { return Json::parse(read_file(path)); }

Rows query(sqlite3 *db, const char *sql, const Args &values = {}) {
  auto q = prepare(db, sql);
  for (size_t i = 0; i < values.size(); ++i) bind_text(q, static_cast<int>(i + 1), values[i]);
  Rows result;
  int rc;
  while ((rc = sqlite3_step(q.get())) == SQLITE_ROW) {
    Args row;
    for (int i = 0; i < sqlite3_column_count(q.get()); ++i) {
      const auto *bytes = sqlite3_column_text(q.get(), i);
      row.emplace_back(bytes ? reinterpret_cast<const char *>(bytes) : "", sqlite3_column_bytes(q.get(), i));
    }
    result.push_back(std::move(row));
  }
  check(rc == SQLITE_DONE, sqlite3_errmsg(db));
  return result;
}

using Pins = std::map<std::string, std::string>;
Pins checksum_list(const fs::path &dir, const std::string &data, const std::string &prefix = {}) {
  Pins out;
  std::istringstream lines(data);
  for (std::string line; std::getline(lines, line);) {
    check(line.size() > 66 && line.substr(64, 2) == "  ", "Malformed checksum list");
    const auto name = line.substr(66);
    if (!name.starts_with(prefix)) continue;
    check(pin(member(dir, name)) == line.substr(0, 64) && out.emplace(name, line.substr(0, 64)).second,
          "Legacy manifest pin mismatch or duplicate: " + name);
  }
  check(!out.empty(), "Empty checksum selection");
  return out;
}

Json pins_json(const Pins &pins) {
  auto out = Json::object();
  for (const auto &[name, hash] : pins) out.set(name, Json::string(hash));
  return out;
}

Json entry(const std::string &id, const std::string &state) {
  auto out = Json::object();
  out.set("id", Json::string(id));
  out.set("state", Json::string(state));
  return out;
}

Rows occurrences(sqlite3 *db, const fs::path &path, const std::string &id) {
  return query(db, "SELECT i.ordinal,i.header_sha256,i.disposition,i.reason,i.activated,r.legacy_row "
                   "FROM inventory i JOIN revision r ON r.key=i.revision WHERE i.path=? AND i.id=? ORDER BY i.ordinal",
               {path, id});
}

Rows files_for(sqlite3 *db, bool templates, const fs::path &catalog, const std::string &ordinal) {
  const auto table = templates ? "template_file" : "picker_file";
  if (query(db, "SELECT name FROM sqlite_master WHERE type='table' AND name=?", {table}).empty()) return {};
  return query(db, templates
      ? "SELECT role,relative_path,sha256 FROM template_file WHERE catalog_input=? AND ordinal=? ORDER BY role,relative_path"
      : "SELECT role,relative_path,sha256 FROM picker_file WHERE catalog_input=? AND ordinal=? ORDER BY role,relative_path",
      {catalog, ordinal});
}

std::string pending_assets(const Json &source, const Rows &rows, const Rows &actual, const Rows &expected) {
  if (rows.empty()) return "missing";
  check(rows.size() == 1 && !rows.front()[3].empty() && rows.front()[4] == "0",
        "Ambiguous, unlabeled or activated legacy occurrence");
  if (canonical(Json::parse(rows.front()[5])) != canonical(source)) return "document_mismatch";
  return actual == expected ? "exact_assets_accounted" : (actual.empty() ? "metadata_only" : "asset_mismatch");
}

bool exact_template_identity(sqlite3 *db, const fs::path &catalog, const Json &row,
                             const Args &occurrence, const Pins &templates,
                             const std::string &license, const std::string &license_pin) {
  auto origin = Json::object();
  for (const auto *name : {"repository", "revision", "source_archive_sha256", "derived_from"})
    origin.set(name, row[name]);
  auto license_asset = Json::object(), implementation = Json::object();
  license_asset.set("path", Json::string(license));
  license_asset.set("sha256", Json::string(license_pin));
  implementation.set("schema", Json::string("unllm.template-package-implementation/1"));
  implementation.set("origin", origin);
  implementation.set("templates", pins_json(templates));
  implementation.set("license", license_asset);
  const auto row_pin = sha256(occurrence[5]), implementation_pin = digest(implementation);
  auto revision = Json::array();
  revision.push(Json::string("unllm.template-package-revision/1"));
  revision.push(Json::string(row_pin));
  revision.push(Json::string(implementation_pin));

  const auto rows = query(db, "SELECT row_sha256,implementation_sha256,revision,origin_json FROM template_inventory "
                              "WHERE catalog_input=? AND ordinal=?", {catalog, occurrence[0]});
  return rows.size() == 1 && rows[0][0] == row_pin && rows[0][1] == implementation_pin &&
         rows[0][2] == digest(revision) && canonical(Json::parse(rows[0][3])) == canonical(origin);
}

Json document(sqlite3 *db, const fs::path &path, const Json &rows, const std::string &kind) {
  auto result = entry(path.filename(), "represented");
  const auto actual_pin = pin(path);
  const auto recorded = query(db, "SELECT bytes_sha256, kind, entries FROM input WHERE path=?", {path});
  const auto scanned = query(db, "SELECT COUNT(*) FROM occurrence WHERE input=?", {path});
  const bool exact = recorded == Rows{{actual_pin, kind, std::to_string(rows.size())}} &&
                     scanned == Rows{{std::to_string(rows.size())}};
  if (!exact) result.set("state", Json::string(recorded.empty() ? "missing" : "document_mismatch"));
  result.set("sha256", Json::string(actual_pin));
  result.set("kind", Json::string(kind));
  result.set("entries", Json::number(rows.size()));
  return result;
}

Json component_bundle(sqlite3 *db, const fs::path &root, const std::string &kind) {
  const auto release = kind == "component_archive";
  if (release)
    (void)checksum_list(root, required_text(read_json(member(root, "verification.json")), "sha256"));
  else
    verify_bundle_files(root, pin(member(root, "SHA256SUMS")));
  const auto catalog = read_json(member(root, "catalog.json"));
  auto result = Json::array();
  result.push(document(db, root / "catalog.json", catalog, "card"));
  for (const auto &[name, key, type] :
       std::initializer_list<std::tuple<const char *, const char *, const char *>>{
           {"components.json", "", "component"}, {"providers/contracts.json", "providers", "binding"},
           {"providers/library.json", "classes", "class"}}) {
    const auto file = member(root, name);
    auto rows = read_json(file);
    if (*key) rows = rows[key];
    check(rows.is_array(), "Unexpected component catalog shape");
    result.push(document(db, file, rows, type));
    auto expected = Rows{};
    for (const auto &row : rows.items()) {
      const std::string header = required_text(row, "header");
      const auto dir = std::string_view(type) == "binding" && fs::is_regular_file(root / "providers" / header)
                           ? "providers" : "headers";
      expected.push_back({required_text(row, std::string_view(type) == "class" ? "brick" : "id"),
                          pin(member(root, fs::path(dir) / header))});
    }
    const auto actual = query(db, "SELECT id,header_sha256 FROM inventory WHERE path=? ORDER BY ordinal", {file});
    if (expected != actual) result.push(entry(name, "implementation_mismatch"));
  }
  const auto trained = member(root, "trained-catalog.json");
  const auto subset = read_json(trained);
  std::set<std::string> cards, seen;
  for (const auto &card : catalog.items()) cards.insert(canonical(card));
  for (const auto &card : subset.items())
    check(cards.contains(canonical(card)) && seen.insert(required_text(card, "id")).second,
          "Trained catalog contains a divergent card");
  auto projection = entry(trained.filename(), "derived_picker_projection");
  projection.set("entries", Json::number(subset.size()));
  projection.set("sha256", Json::string(pin(trained)));
  result.push(projection);
  return result;
}

Json templates(sqlite3 *db, const fs::path &root) {
  const auto catalog = member(root, "catalog.json");
  const auto manifest = read_json(catalog);
  const auto rows = manifest["entries"];
  check(manifest["schema_version"].integer() == 1 && rows.is_array(), "Unsupported template catalog");
  auto result = Json::array();
  result.push(document(db, catalog, rows, "template-package"));
  for (const auto &row : rows.items()) {
    const auto id = required_text(row, "id"), license = required_text(row, "license_file");
    const auto license_pin = pin(member(root, license));
    Rows assets{{"license", license, license_pin}};
    Pins sources;
    for (const auto &file : row["files"].items()) {
      const auto name = (fs::path(id) / file.text()).generic_string();
      check(sources.emplace(name, pin(member(root, name))).second, "Duplicate template file");
    }
    for (const auto &[name, hash] : sources) assets.push_back({"template", name, hash});
    const auto ledger_rows = occurrences(db, catalog, id);
    const auto actual = ledger_rows.empty() ? Rows{} : files_for(db, true, catalog, ledger_rows.front()[0]);
    auto state = pending_assets(row, ledger_rows, actual, assets);
    if (state == "exact_assets_accounted" &&
        !exact_template_identity(db, catalog, row, ledger_rows.front(), sources, license, license_pin))
      state = "template_identity_mismatch";
    auto detail = entry(id, state);
    detail.set("language", row["language"]);
    detail.set("template_files", pins_json(sources));
    detail.set("license_file", Json::string(license));
    detail.set("license_sha256", Json::string(license_pin));
    detail.set("upstream_revision", row["revision"]);
    if (!ledger_rows.empty()) detail.set("ledger_disposition", Json::string(ledger_rows.front()[2]));
    result.push(detail);
  }
  return result;
}

Json picker(sqlite3 *db, const fs::path &corpus, const fs::path &root) {
  const auto catalog = member(root, "catalog.json");
  const auto rows = read_json(catalog), payloads = read_json(member(root, "payloads.json")),
             provenance = read_json(member(root, "provenance.json"));
  auto result = Json::array();
  result.push(document(db, catalog, rows, "card"));
  result.push(document(db, root / "payloads.json", Json::array(), "picker-payload-manifest"));
  result.push(document(db, root / "provenance.json", Json::array(), "picker-provenance-manifest"));
  std::set<std::string> ids;
  for (const auto &row : rows.items()) {
    const auto id = required_text(row, "id");
    check(ids.insert(id).second && payloads[id].is_object() && provenance[id]["files"].is_array(),
          "Picker manifest does not cover exact card");
    Rows expected;
    for (const auto &file : provenance[id]["files"].items()) {
      const auto name = required_text(file, "path"), digest = pin(member(corpus, name));
      check(digest == required_text(file, "sha256"), "Legacy donor pin mismatch");
      expected.push_back({"donor", name, digest});
    }
    for (const auto &[name, expected_pin] : payloads[id].members()) {
      const auto digest = pin(member(root, fs::path("blocks") / id / name));
      check(digest == expected_pin.text(), "Legacy payload pin mismatch");
      expected.push_back({"payload", "blocks/" + id + "/" + name, digest});
    }
    std::sort(expected.begin(), expected.end());
    const auto ledger_rows = occurrences(db, catalog, id);
    auto detail = entry(id, pending_assets(row, ledger_rows, ledger_rows.empty() ? Rows{} :
                                         files_for(db, false, catalog, ledger_rows.front()[0]), expected));
    detail.set("asset_references", Json::number(expected.size()));
    result.push(detail);
  }
  check(rows.size() == payloads.size() && rows.size() == provenance.size(), "Extra picker manifest card");
  return result;
}

std::string archive_alias_state(sqlite3 *db, const fs::path &catalog,
                                const fs::path &target, const Json &cards) {
  if (query(db, "SELECT name FROM sqlite_master WHERE type='view' AND name='picker_alias_inventory'").empty())
    return "verified_archive_alias_only";
  const auto rows = query(db, R"SQL(
    SELECT a.ordinal,a.card_id,a.revision,a.disposition,a.activated,a.target_catalog,a.target_ordinal,
           t.card_id,t.revision,t.activated
    FROM picker_alias_inventory a
    LEFT JOIN picker_inventory t ON t.catalog_input=a.target_catalog AND t.ordinal=a.target_ordinal
    WHERE a.catalog_input=? ORDER BY a.ordinal
  )SQL", {catalog});
  if (rows.empty()) return "verified_archive_alias_only";
  if (rows.size() != cards.size()) return "archive_alias_mismatch";
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto &r = rows[i];
    const auto id = required_text(cards.at(i), "id");
    const auto ordinal = std::to_string(i);
    if (r[0] != ordinal || r[1] != id || r[2].empty() || r[3] != "legacy-only pending review" ||
        r[4] != "0" || r[5] != target.string() || r[6] != ordinal || r[7] != id || r[8] != r[2] || r[9] != "0")
      return "archive_alias_mismatch";
  }
  return "explicit_archive_join";
}

bool exact_block_identity(sqlite3 *db, const fs::path &catalog, const Args &row,
                           const Json &source, const Pins &payload, const Pins &donors) {
  const auto payload_pin = digest(pins_json(payload));
  auto origin = source["files"].is_array() ? source["origin"] : source;
  auto donor_identity = Json::object(), implementation = Json::object();
  donor_identity.set("origin", origin);
  donor_identity.set("selector", source["selector"]);
  donor_identity.set("files", pins_json(donors));
  const auto donor_pin = digest(donor_identity);
  implementation.set("schema", Json::string("unllm.picker-implementation/1"));
  implementation.set("payload_map_sha256", Json::string(payload_pin));
  implementation.set("donor_identity_sha256", Json::string(donor_pin));
  const auto implementation_pin = digest(implementation);
  const auto row_pin = sha256(row[5]);
  auto revision = Json::array();
  revision.push(Json::string("unllm.picker-card-revision/1"));
  revision.push(Json::string(row_pin));
  revision.push(Json::string(implementation_pin));
  const auto rows = query(db, R"SQL(
    SELECT revision,row_sha256,implementation_sha256,payload_sha256,donor_sha256,
           origin_json,selector_json,payload_input,provenance_input
    FROM picker_inventory WHERE catalog_input=? AND ordinal=?
  )SQL", {catalog, row[0]});
  return rows.size() == 1 && rows[0][0] == digest(revision) && rows[0][1] == row_pin &&
         rows[0][2] == implementation_pin && rows[0][3] == payload_pin && rows[0][4] == donor_pin &&
         canonical(Json::parse(rows[0][5])) == canonical(source["origin"]) &&
         canonical(Json::parse(rows[0][6])) == canonical(source["selector"]) &&
         rows[0][7] == (catalog.parent_path() / "payloads.sha256").string() &&
         rows[0][8] == (catalog.parent_path() / "sources.json").string();
}

Json frozen_blocks(sqlite3 *db, const fs::path &corpus, const fs::path &root) {
  const auto catalog = member(root, "catalog.json");
  const auto rows = read_json(catalog), origins = read_json(member(root, "sources.json"));
  const auto assets = checksum_list(root, read_file(member(root, "payloads.sha256")), "blocks/");
  std::map<std::string, Rows> by_card;
  for (const auto &[name, hash] : assets) {
    const auto path = fs::path(name);
    const auto id = std::next(path.begin())->string();
    by_card[id].push_back({"payload", name, hash});
  }
  size_t physical_assets = 0;
  for (const auto &e : fs::recursive_directory_iterator(root / "blocks")) {
    if (fs::is_directory(e.symlink_status())) continue;
    check(fs::is_regular_file(e.symlink_status()) && assets.contains(e.path().lexically_relative(root).generic_string()),
          "Unmanifested frozen block asset");
    ++physical_assets;
  }
  check(physical_assets == assets.size(), "Frozen block inventory is incomplete");
  auto result = Json::array();
  result.push(document(db, catalog, rows, "card"));
  const auto joined = query(db, "SELECT ordinal FROM picker_join WHERE catalog_input=? ORDER BY ordinal", {catalog});
  if (!joined.empty()) {
    result.push(document(db, root / "payloads.sha256", Json::array(), "picker-payload-manifest"));
    result.push(document(db, root / "sources.json", Json::array(), "picker-provenance-manifest"));
    result.push(document(db, root / "reviews.json", Json::array(), "picker-review-metadata"));
  }
  for (const auto &row : rows.items()) {
    const auto id = required_text(row, "id");
    check(by_card.contains(id) && origins.contains(id), "Payload manifest lacks exact block or origin");
    auto expected = by_card.extract(id).mapped();
    const auto payload_count = expected.size();
    const auto ledger_rows = occurrences(db, catalog, id);
    const auto source = origins[id];
    Pins payload, donors;
    for (const auto &asset : expected) payload.emplace(asset[1].substr(id.size() + 8), asset[2]);
    auto add_donor = [&](const std::string &name, const std::string &sha) {
      check(pin(member(corpus, name)) == sha && donors.emplace(name, sha).second,
            "Invalid or repeated B16 donor: " + name);
      expected.push_back({"donor", name, sha});
    };
    if (source["files"].is_array() && source["files"].size() > 0) {
      for (const auto &file : source["files"].items())
        add_donor(required_text(file, "path"), required_text(file, "sha256"));
    } else {
      const auto sha = required_text(source, "sha256");
      check(payload.size() == 1 && payload.begin()->second == sha, "B16 source and payload differ");
      if (source["rel"].is_string())
        add_donor("boilerplate-sources/survey-01/" + source["rel"].text(), sha);
      else
        check(source["origin"].is_string() && source["libraries"].is_array() && source["apis"].is_array() &&
              source["libraries"].size() > 0 && source["apis"].size() > 0, "Incomplete B16 adapter provenance");
    }
    std::sort(expected.begin(), expected.end());
    const auto actual = ledger_rows.empty() ? Rows{} : files_for(db, false, catalog, ledger_rows.front()[0]);
    auto state = pending_assets(row, ledger_rows, actual, expected);
    if (state == "exact_assets_accounted" &&
        (ledger_rows.front()[2] != "legacy-only pending review" ||
         !exact_block_identity(db, catalog, ledger_rows.front(), source, payload, donors)))
      state = "block_identity_mismatch";
    auto detail = entry(id, state);
    detail.set("expected_assets", Json::number(payload_count));
    detail.set("origin_sha256", Json::string(digest(source)));
    if (!joined.empty()) detail.set("expected_donor_references", Json::number(donors.size()));
    result.push(detail);
  }
  check(by_card.empty() && origins.size() == rows.size(), "Block manifest has unlisted cards");
  return result;
}

Json emitter_library(sqlite3 *db, const fs::path &root) {
  const auto library = member(root, "library.txt");
  const auto expected = checksum_list(root, read_file(member(root, "frozen.sha256")));
  check(expected.contains("library.txt"), "Emitter library was not pinned");
  std::istringstream lines(read_file(library));
  std::set<std::string> roles;
  auto result = Json::array(), source_rows = Json::array();
  const auto frozen_pin = pin(member(root, "frozen.sha256")), source_pin = pin(member(root, "provenance.txt"));
  for (std::string line; std::getline(lines, line);) {
    if (line.empty() || line.starts_with("#")) continue;
    std::istringstream row(line);
    std::string id, callable, header, packages, delimiter;
    check(bool(row >> id >> callable >> header >> packages >> delimiter) &&
              delimiter == ":" && roles.insert(id).second, "Invalid emitter library row");
    const auto name = "bricks/" + header;
    check(expected.contains(name), "Emitter header absent from frozen manifest");
    const auto ledger_rows = occurrences(db, library, id);
    auto row_record = Json::object();
    row_record.set("id", Json::string(id));
    row_record.set("call", Json::string(callable));
    row_record.set("header", Json::string(name));
    row_record.set("line_sha256", Json::string(sha256(line)));
    row_record.set("frozen_manifest_sha256", Json::string(frozen_pin));
    row_record.set("provenance_sha256", Json::string(source_pin));
    auto package_list = Json::array(), requirements = Json::array();
    if (packages != "-") {
      std::istringstream split(packages);
      for (std::string package; std::getline(split, package, ',');)
        package_list.push(Json::string(package));
    }
    for (std::string need; row >> need;) requirements.push(Json::string(need));
    row_record.set("packages", package_list);
    row_record.set("required_roles", requirements);
    source_rows.push(row_record);
    const auto actual = ledger_rows.size() == 1 && !ledger_rows.front()[1].empty()
                            ? Rows{{"header", name, ledger_rows.front()[1]}} : Rows{};
    auto state = pending_assets(row_record, ledger_rows, actual, {{"header", name, expected.at(name)}});
    if (state == "exact_assets_accounted" &&
        (ledger_rows.front()[0] != std::to_string(result.size()) || ledger_rows.front()[2] != "legacy-only pending review"))
      state = "ordered_role_mismatch";
    auto detail = entry(id, state);
    detail.set("row_sha256", Json::string(sha256(line)));
    detail.set("header", Json::string(name));
    detail.set("header_sha256", Json::string(expected.at(name)));
    result.push(detail);
  }
  if (!query(db, "SELECT path FROM input WHERE path=?", {library}).empty()) {
    result.push(document(db, library, source_rows, "library-role"));
    result.push(document(db, root / "frozen.sha256", Json::array(), "library-checksums"));
    result.push(document(db, root / "provenance.txt", Json::array(), "library-provenance"));
  }
  return result;
}

struct StageInput {
  fs::path root;
  Json pins;

  Json json(const std::string &name) const { return pinned_json(member(root, name), required_text(pins, name)); }
};

struct Admission {
  std::string kind, id, input, view, ordinal, raw_hash, header_hash, contract_hash, schema;
  Json qualification, claims;
};

Admission admission(const StageInput &stage, const char *kind, const char *name, const char *view,
                    const Json &raw, size_t ordinal, const Json &contract, const std::string &hash) {
  const auto source = contract["source"];
  const auto header = "bundle/" + required_text(source, "header");
  const auto implementation = required_text(source, "implementation_sha256");
  const auto file = member(stage.root, header);
  check(file.filename() == required_text(raw, "header") && required_text(stage.pins, header) == implementation &&
        pin(file) == implementation, "Admitted implementation differs from its pinned source");
  auto claims = Json::object();
  for (const auto &[name, claim] : contract["claims"].members()) claims.set(name, claim["status"]);
  const auto qualification = contract["qualification"];
  const bool is_class = std::string_view(kind) == "class";
  check(qualification["level"].text() == (is_class ? "ordinary-header-tested" : "ordinary-emission-tested"),
        "Unexpected admitted qualification level");
  return {kind, required_text(raw, is_class ? "brick" : "id"), name, view, std::to_string(ordinal), digest(raw),
          implementation, hash, required_text(contract, "schema"), qualification, claims};
}

std::vector<Admission> stage_admissions(const StageInput &stage, const Json &interfaces, const std::string &package_pin) {
  std::vector<Admission> expected;
  constexpr auto rows_name = "bundle/providers/contracts.json";
  const auto rows = stage.json(rows_name)["providers"];
  check(rows.is_array(), "Invalid staged raw binding document");
  const auto add_row = [&](const char *view, const Json &contract, const Json &key, const std::string &hash) {
    const auto iface = contract["interface"];
    std::vector<Admission> matches;
    for (size_t ordinal = 0; ordinal < rows.size(); ++ordinal) {
      const auto raw = rows.at(ordinal);
      if (raw["brick"].text() != contract["provider_id"].text() ||
          raw["from"].text() != iface["structural_input"].text() ||
          raw["to"].text() != iface["structural_output"].text()) continue;
      const auto id = required_text(raw, "id");
      if (key.null() ? raw["effect"].text() != contract["capability_id"].text() : id != key["binding_id"].text()) continue;
      check(raw["call"].text() == iface["callable"].text(), "Staged callable differs from raw binding");
      matches.push_back(admission(stage, "binding", rows_name, view, raw, ordinal, contract, hash));
    }
    check(matches.size() == 1, "Expected one raw binding for admitted contract: " + hash);
    expected.push_back(std::move(matches.front()));
  };
  const auto contracts = stage.json("contracts.json");
  check(contracts.is_array(), "Invalid staged contract document");
  for (const auto &contract : contracts.items()) add_row("compatibility", contract, Json{}, record_hash(contract));

  const auto exact = interfaces["qualified_bindings"];
  if (!exact.null()) {
    check(exact["version"].text() == "unllm.qualified-row-bindings/1", "Unknown exact binding interface");
    const auto records_path = required_text(exact, "records");
    const auto records = stage.json(records_path);
    check(records["schema"].text() == exact["version"].text() && records["records"].is_array(),
          "Invalid exact binding document");
    for (const auto &record : records["records"].items()) {
      const auto name = required_text(record, "contract");
      const auto contract = stage.json(name), binding = record["binding"], key = binding["key"];
      check(digest(key) == required_text(binding, "logical_id") &&
            key["component_id"].text() == contract["provider_id"].text() &&
            key["from"].text() == contract["interface"]["structural_input"].text() &&
            key["to"].text() == contract["interface"]["structural_output"].text(),
            "Exact binding key differs from its contract");
      add_row("opt-in", contract, key, required_text(stage.pins, name));
      check(expected.back().contract_hash == binding["contract_sha256"].text() &&
            expected.back().raw_hash == binding["binding_sha256"].text() &&
            expected.back().header_hash == binding["header_sha256"].text(), "Exact binding pins disagree");
      const auto original_manifest = required_text(record, "manifest"), registry = required_text(record, "source_registry");
      const auto registry_pin = required_text(contract["source"], "source_registry_sha256");
      check(required_text(stage.pins, original_manifest) == required_text(record, "manifest_sha256") &&
            required_text(stage.pins, registry) == registry_pin &&
            pin(member(stage.root, original_manifest)) == required_text(record, "manifest_sha256") &&
            pin(member(stage.root, registry)) == registry_pin, "Exact binding provenance differs from its source pins");
      auto provenance = record.clone();
      provenance.set("schema", Json::string("unllm.migration-opt-in-provenance/1"));
      provenance.set("view", Json::string("opt-in"));
      provenance.set("package_sha256", Json::string(package_pin));
      provenance.set("records", Json::string(records_path));
      provenance.set("records_sha256", stage.pins[records_path]);
      provenance.set("source_registry_sha256", Json::string(registry_pin));
      expected.back().qualification = contract["qualification"].clone();
      expected.back().qualification.set("provenance", provenance);
    }
  }

  const auto library = interfaces["library_class"];
  if (!library.null()) {
    check(library["version"].text() == "unllm.library-class/1", "Unknown class interface");
    constexpr auto classes_name = "bundle/providers/library.json";
    const auto raw_classes = stage.json(classes_name)["classes"];
    const auto classes = stage.json(required_text(library, "contracts"));
    check(classes.is_array() && raw_classes.is_array(), "Invalid staged class document");
    for (const auto &contract : classes.items()) {
      const auto iface = contract["interface"];
      const auto previous = expected.size();
      for (size_t ordinal = 0; ordinal < raw_classes.size(); ++ordinal) {
        const auto raw = raw_classes.at(ordinal);
        if (raw["brick"].text() != contract["provider_id"].text()) continue;
        check(raw["type"].text() == iface["type"].text() && raw["header"].text() == iface["header"].text(),
              "Typed class differs from the staged raw descriptor");
        expected.push_back(admission(stage, "class", classes_name, "library-class", raw, ordinal,
                                     contract, record_hash(contract)));
      }
      check(expected.size() == previous + 1, "Expected one raw descriptor for admitted class");
    }
  }
  return expected;
}

Json reviewed_stage_join(sqlite3 *db, const fs::path &root, const Json &manifest, const std::string &pin) {
  const StageInput stage{root, manifest["files"]};
  const auto expected = stage_admissions(stage, manifest["interfaces"], pin);
  const auto occurrences = query(db, R"SQL(
    SELECT i.kind,i.id,i.path,i.ordinal,i.revision,r.row_sha256,r.legacy_row,i.header_sha256,
           i.contract_hash,i.new_contract_version,i.disposition,i.reason,i.qualification,i.claim_status,
           i.activated,i.legacy_document_sha256
    FROM inventory i JOIN revision r ON r.key=i.revision
    WHERE i.role='reviewed stage input' AND i.kind IN('binding','class')
    ORDER BY i.kind,i.id,i.path,i.ordinal
  )SQL");
  using Key = std::pair<std::string, std::string>;
  std::map<Key, Rows> by_identity;
  for (const auto &row : occurrences) by_identity[{row[0], row[1]}].push_back(row);
  std::map<std::string, std::string> views;
  for (const auto &item : expected)
    check(views.emplace(item.contract_hash, item.view).second, "Admitted contract resolves to multiple source views");

  auto entries = Json::array(), unexpected = Json::array();
  std::map<std::string, int> counts;
  std::set<Key> visited;
  for (const auto &item : expected) {
    const Key key{item.kind, item.id};
    check(visited.insert(key).second, "Duplicate admitted identity: " + item.id);
    const auto &rows = by_identity[key];
    std::string state;
    auto detail = Json::object();
    detail.set("kind", Json::string(item.kind));
    detail.set("id", Json::string(item.id));
    detail.set("source_view", Json::string(item.view));
    detail.set("expected_contract_sha256", Json::string(item.contract_hash));
    detail.set("binding_sha256", Json::string(item.raw_hash));
    detail.set("header_sha256", Json::string(item.header_hash));
    detail.set("occurrences", Json::number(rows.size()));
    if (rows.empty()) state = "missing_occurrence";
    else if (rows.size() != 1) state = "duplicate_occurrence";
    else {
      const auto &row = rows.front();
      const auto &actual = row[8];
      const auto actual_view = views.find(actual);
      auto revision = Json::array();
      for (const auto *value : {&item.kind, &row[5], &item.header_hash}) revision.push(Json::string(*value));
      detail.set("ledger_revision", Json::string(row[4]));
      detail.set("ledger_contract_sha256", Json::string(actual));
      detail.set("ledger_source_view", actual_view == views.end() ? Json{} : Json::string(actual_view->second));
      detail.set("ledger_disposition", Json::string(row[10]));
      if (row[2] != (root / item.input).string() || row[3] != item.ordinal ||
          sha256(row[6]) != row[5] || digest(Json::parse(row[6])) != item.raw_hash ||
          row[7] != item.header_hash || row[4] != record_hash(revision) ||
          row[15] != required_text(stage.pins, item.input))
        state = "binding_or_header_mismatch";
      else if (actual.empty()) state = "missing_contract_link";
      else if (actual != item.contract_hash) state = "wrong_contract_link";
      else if (row[9] != item.schema || row[10] != "qualified in isolated stage" || row[11].empty() ||
               row[12].empty() || canonical(Json::parse(row[12])) != canonical(item.qualification) ||
               row[13].empty() || canonical(Json::parse(row[13])) != canonical(item.claims) || row[14] != "0")
        state = "scoped_disposition_mismatch";
      else state = "linked";
    }
    detail.set("state", Json::string(state));
    ++counts[state];
    entries.push(detail);
  }
  for (const auto &row : occurrences) {
    if (visited.contains({row[0], row[1]}) || row[8].empty()) continue;
    auto detail = entry(row[1], "unadmitted_contract_link");
    detail.set("kind", Json::string(row[0]));
    detail.set("ledger_revision", Json::string(row[4]));
    detail.set("ledger_contract_sha256", Json::string(row[8]));
    unexpected.push(detail);
  }
  for (const auto &row : query(db, "SELECT kind,id,revision,contract_hash,role FROM inventory "
                                  "WHERE contract_hash<>'' AND role<>'reviewed stage input' ORDER BY role,kind,id,revision")) {
    const auto scope = views.find(row[3]);
    if (scope == views.end() || scope->second != "opt-in") continue;
    auto detail = entry(row[1], "opt_in_link_outside_reviewed_stage");
    detail.set("kind", Json::string(row[0]));
    detail.set("ledger_revision", Json::string(row[2]));
    detail.set("ledger_contract_sha256", Json::string(row[3]));
    detail.set("ledger_role", Json::string(row[4]));
    unexpected.push(detail);
  }
  auto totals = Json::object();
  for (const auto &[state, count] : counts) totals.set(state, Json::number(count));
  auto result = Json::object();
  result.set("schema", Json::string("unllm.h1b-reviewed-stage-join/1"));
  result.set("entries", entries);
  result.set("states", totals);
  result.set("unexpected_links", unexpected);
  result.set("matches", Json::boolean(static_cast<size_t>(counts["linked"]) == expected.size() && unexpected.size() == 0));
  return result;
}

} // namespace

int main(int argc, char **argv) try {
  const bool exact = argc == 11 && std::string_view(argv[10]) == "--reviewed-stage";
  check(argc == 10 || exact, "Usage: v5-h1b-legacy-coverage CORPUS PROFILE PROFILE_PIN CANDIDATE_MANIFEST CANDIDATE_PIN LEDGER LEDGER_PIN SUMMARY SUMMARY_PIN [--reviewed-stage]");
  const fs::path corpus = argv[1], ledger = argv[6], summary_path = argv[8];
  check(pin(argv[2]) == argv[3] && pin(argv[4]) == argv[5] && pin(summary_path) == argv[9],
        "Legacy coverage input pin mismatch");
  const auto profile = read_json(argv[2]), summary = read_json(summary_path);
  check(profile["schema"].text() == "unllm.legacy-inventory-scope/1" &&
            summary["schema"].text() == "unllm.migration-inventory/1" &&
            summary["manifest_sha256"].text() == argv[5] && summary["ledger_sha256"].text() == argv[7],
        "Legacy ledger and candidate are not joined");
  const PinnedDatabase db(ledger, argv[7]);
  check(query(db.get(), "PRAGMA integrity_check") == Rows{{"ok"}} &&
            query(db.get(), "PRAGMA foreign_key_check").empty(), "Invalid migration ledger");

  auto packages = Json::array();
  auto counts = std::map<std::string, int>{};
  for (const auto &source : profile["sources"].items()) {
    const auto path = required_text(source, "path"), kind = required_text(source, "format");
    auto root = corpus / path;
    check(!fs::path(path).is_absolute() && fs::path(path).lexically_normal() == fs::path(path) &&
              *fs::path(path).begin() != "..", "Invalid legacy source location");
    if (kind == "component_active") {
      root = fs::canonical(root);
      check(root == summary["active"].text() &&
                source["pins"]["SHA256SUMS"].text() == summary["active_manifest_sha256"].text(),
            "Legacy coverage active generation differs from the snapshot");
    }
    check(fs::is_directory(root) && fs::canonical(root) == root, "Missing or redirected legacy catalog");
    for (const auto &[name, expected_pin] : source["pins"].members())
      check(pin(member(root, name)) == expected_pin.text(), "Supported catalog pin changed: " + path + "/" + name);
    auto checks = Json::array();
    if (kind.starts_with("component_")) checks = component_bundle(db.get(), root, kind);
    else if (kind == "template") checks = templates(db.get(), root);
    else if (kind == "installed_picker") checks = picker(db.get(), corpus, root);
    else if (kind == "frozen_blocks") checks = frozen_blocks(db.get(), corpus, root);
    else if (kind == "emitter_library") checks = emitter_library(db.get(), root);
    else if (kind == "picker_archive_alias") {
      const auto target = corpus / required_text(source, "alias_target");
      for (const auto &name : {"catalog.json", "provenance.json"})
        check(pin(member(root, name)) == pin(member(target, name)), "Picker snapshot diverges from installed library");
      const auto catalog = member(root, "catalog.json");
      const auto cards = read_json(catalog);
      checks.push(document(db.get(), catalog, cards, "card"));
      const auto state = archive_alias_state(db.get(), catalog, target / "catalog.json", cards);
      if (state == "explicit_archive_join")
        checks.push(document(db.get(), root / "provenance.json", Json::array(), "picker-provenance-manifest"));
      auto alias = entry(path, state);
      alias.set("target", source["alias_target"]);
      alias.set("card_count", Json::number(cards.size()));
      checks.push(alias);
    } else if (kind == "external_package_discovery") {
      const auto files = checksum_list(root, read_file(member(root, "inputs.sha256")));
      auto detail = entry(path, "excluded_external_package_discovery");
      detail.set("manifest_members", pins_json(files));
      checks.push(detail);
    } else throw Unsupported("Unknown legacy inventory format: " + kind);
    for (const auto &check : checks.items()) ++counts[required_text(check, "state")];
    auto package = source;
    package.set("checks", checks);
    packages.push(package);
  }
  auto states = Json::object();
  for (const auto &[name, count] : counts) states.set(name, Json::number(count));
  auto out = Json::object();
  out.set("schema", Json::string("unllm.h1b-legacy-coverage/1"));
  out.set("candidate_sha256", Json::string(argv[5]));
  out.set("ledger_sha256", Json::string(argv[7]));
  out.set("summary_sha256", Json::string(argv[9]));
  out.set("profile_sha256", Json::string(argv[3]));
  out.set("packages", packages);
  out.set("states", states);
  out.set("scope_limitations", profile["scope_limitations"]);
  auto passed = true;
  if (exact) {
    const auto root = fs::path(argv[4]).parent_path();
    check(fs::canonical(root) == root && summary["package"].text() == root.string(), "Ledger does not name the reviewed stage");
    const auto join = reviewed_stage_join(db.get(), root, read_json(argv[4]), argv[5]);
    out.set("reviewed_stage", join);
    passed = join["matches"].flag();
  }
  check(fs::create_directory("trial"), "Legacy coverage output exists");
  save("trial/receipt.json", canonical(out) + "\n");
  return passed ? 0 : 3;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 2;
}
