// Derive the public B41 ledger from retained requests, model events, and test
// receipts.
#include "benchmark.h"
#include <QTemporaryDir>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <unistd.h>
using namespace unllm::native;
namespace hard_suite {
namespace {
Json pick(const Json &a, const std::string &field) {
  auto list = Json::array();
  for (auto &v : a.items())
    if (v.is_object())
      list.push(v[field]);
  return list;
}
std::string fraction(const Json &bits) {
  if (!bits.size())
    return "—";
  int n = 0;
  for (auto &[k, b] : bits.members())
    n += b.flag();
  return std::to_string(n) + "/" + std::to_string(bits.size());
}
std::string diagnosis(const fs::path &dir, const Json &row) {
  auto result = row["result"].text(), stage = row["pipeline_stage"].text();
  if (result == "withheld")
    return "unverified_requirements";
  if (result == "wrong_delivery")
    return "withheld_fixture_failed";
  if (stage == "after_edit") {
    if (row["checks"].contains("edit"))
      return "edited_program_failed_development_checks";
    if (fs::exists(dir / "run/edit-build.log"))
      return "edited_source_failed_to_build";
  }
  if (result == "no_usable_hosted_response") {
    if (read_file(dir / "runner.log").find("Unexpected OpenCode tool action") !=
        std::string::npos)
      return "hosted_tool_action_rejected";
    for (auto &call : row["calls"].items())
      for (auto &e : call["errors"].items()) {
        auto name = e.text();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        if (name.find("quota") != name.npos ||
            name.find("free-limit") != name.npos)
          return "no_usable_response_after_quota";
      }
    return result;
  }
  return stage;
}
Json optional_json(const fs::path &p) {
  try {
    return read(p);
  } catch (const std::runtime_error &) {
    return {};
  }
}
void usage(Json &call, const fs::path &p) {
  bool skip = fs::exists(p / "cooldown.json");
  call.set("cooldown_skip", Json::boolean(skip));
  call.set("network_attempt", Json::boolean(!skip));
  auto model = call["model"].text();
  Json u;
  if (model.starts_with("ovhcloud/"))
    u = optional_json(p / "reply.json")["usage"];
  else if (model.starts_with("aihorde/")) {
    auto g = optional_json(p / "status.json")["generations"];
    if (g.size()) {
      u = Json::object();
      for (auto k :
           {"prompt_tokens", "completion_tokens", "reasoning_tokens"}) {
        auto value = g.at(0)[k];
        if (value.is_integer())
          u.set(k, value);
      }
    }
  }
  if (!u.size())
    return;
  call.set("provider_usage", u);
  if (!call["tokens"].size() && u["prompt_tokens"].is_integer() &&
      u["completion_tokens"].is_integer()) {
    auto t = Json::object();
    t.set("input", u["prompt_tokens"]);
    t.set("output", u["completion_tokens"]);
    t.set("reasoning",
          u.contains("reasoning_tokens")
              ? u["reasoning_tokens"]
              : u["completion_tokens_details"]["reasoning_tokens"]);
    t.set("cache", Json::object());
    auto list = Json::array();
    list.push(t);
    call.set("tokens", list);
  }
}
void enrich(const fs::path &dir, Json &row) {
  auto run = dir / "run";
  row.set("pipeline_verdict", read(run / "result.json"));
  auto helpers = read(run / "components/helpers.json"),
       selected = read(run / "selection.json");
  row.set("component_picks", helpers.null() ? Json() : pick(helpers, "id"));
  row.set("adapter_picks", selected.is_object() ? (selected.contains("selected")
                                                       ? selected["selected"]
                                                       : Json::array())
                                                : Json());
  auto models = Json::object();
  for (auto k : {"interpret", "edit"}) {
    auto link = run / "calls" / k / "response.json";
    if (fs::is_symlink(link) && fs::is_regular_file(link))
      models.set(k, Json::string(trim(read_file(
                        fs::canonical(link).parent_path() / "model.txt"))));
  }
  row.set("selected_models", models);
  row.set("interpretation_received",
          Json::boolean(models.contains("interpret")));
  for (auto &c : row["calls"].items())
    usage(c, run / "calls" / c["stage"].text() / "attempts" /
                 std::to_string(c["attempt"].integer()));
  auto edit = read(run / "calls/edit/response.json");
  Json op;
  if (edit.is_object() &&
      (!edit.contains("functions") || edit["functions"].is_array()) &&
      (!edit.contains("edits") || edit["edits"].is_array())) {
    op = Json::object();
    op.set("functions", pick(edit["functions"], "name"));
    op.set("files", pick(edit["edits"], "file"));
  }
  row.set("edit_operations", op);
  row.set("diagnosis", Json::string(diagnosis(dir, row)));
}
using Fields = std::map<std::string, std::string>;
Fields tabulate(const Json &row) {
  Fields v;
  for (auto k : {"id", "family", "result", "pipeline_stage", "diagnosis"})
    v[k] = row[k].text();
  v["interpreter"] = row["selected_models"]["interpret"].text();
  v["editor_model"] = row["selected_models"]["edit"].text();
  v["initial"] = fraction(row["initial"]);
  v["edited"] = fraction(row["checks"]["edit"]);
  v["held"] = fraction(row["held"]);
  if (!row["component_picks"].null())
    v["component_picks"] = std::to_string(row["component_picks"].size());
  v["edit_requested"] = row["editor"].flag() ? "yes" : "no";
  v["seconds"] = canonical(row["seconds"]);
  std::map<std::string, int64_t> totals;
  int submitted = 0, skipped = 0, known = 0;
  for (auto &c : row["calls"].items()) {
    if (c["network_attempt"].flag())
      ++submitted;
    else
      ++skipped;
    known += c["tokens"].size() > 0;
    for (auto &t : c["tokens"].items()) {
      for (auto k : {"input", "output", "reasoning"})
        if (t[k].is_integer())
          totals[k] += t[k].integer();
      for (auto k : {"read", "write"})
        if (t["cache"][k].is_integer())
          totals["cache_" + std::string(k)] += t["cache"][k].integer();
    }
  }
  v["hosted_attempts"] = std::to_string(submitted);
  v["cooldown_skips"] = std::to_string(skipped);
  v["attempts_with_token_data"] = std::to_string(known);
  for (auto &[k, n] : totals)
    v[k] = std::to_string(n);
  return v;
}
} // namespace
void report(const fs::path &raw, const fs::path &out) {
  const std::vector<std::string> keys = {"id",
                                         "family",
                                         "result",
                                         "pipeline_stage",
                                         "diagnosis",
                                         "interpreter",
                                         "editor_model",
                                         "initial",
                                         "component_picks",
                                         "edit_requested",
                                         "edited",
                                         "held",
                                         "seconds",
                                         "hosted_attempts",
                                         "cooldown_skips",
                                         "attempts_with_token_data",
                                         "input",
                                         "output",
                                         "reasoning",
                                         "cache_read",
                                         "cache_write"};
  auto detail = Json::array();
  std::ostringstream tsv, md;
  auto line = [&](const std::vector<std::string> &fields) {
    bool first = true;
    for (auto &s : fields) {
      if (!first)
        tsv << '\t';
      first = false;
      if (s.find_first_of("\t\r\n") != s.npos)
        throw std::runtime_error("Unexpected TSV field");
      tsv << s;
    }
    tsv << '\n';
  };
  line(keys);
  std::map<std::string, int> counts;
  int correct = 0, requested_edit = 0, behaviour = 0;
  for (auto &task : read(suite / "gold.json").items()) {
    auto id = task["id"].text();
    auto dir = raw / id;
    auto r = read(dir / "receipt.json");
    Fields v{{"id", id}, {"family", task["family"].text()}};
    if (r.null())
      v["result"] = fs::is_directory(dir / "run") ? "in_progress" : "queued";
    else {
      enrich(dir, r);
      detail.push(r);
      v = tabulate(r);
      correct += v["result"].starts_with("passed_");
      requested_edit += r["editor"].flag();
      behaviour += passed(r["held"]) &&
                   passed(delivered_checks(r["checks"], r["pipeline_verdict"]));
    }
    ++counts[v["result"]];
    std::vector<std::string> cells;
    for (auto &k : keys)
      cells.push_back(v[k]);
    line(cells);
  }
  md << "# Hard end-user benchmark results\n\n"
     << detail.size() << "/100 requests finished. " << correct
     << " verified deliveries. " << requested_edit
     << " requests reached the editor. " << behaviour
     << " final candidates passed all five fixtures.\n\n| Outcome | Requests "
        "|\n|---|---:|\n";
  for (auto &[k, n] : counts)
    md << "| " << k << " | " << n << " |\n";
  md << "\nThe project authored the requests and fixtures. The TSV records "
        "per-request outcomes, hosted attempts, observed tokens and held "
        "checks.\n";
  save(out / "results.tsv", tsv.str());
  save(out / "receipts.json", detail.dump() + "\n");
  save(out / "RESULTS.md", md.str());
  std::cout << detail.size() << " receipts, " << correct
            << " verified deliveries\n";
}
void audit(const fs::path &raw, const fs::path &out) {
  auto recorded = read(suite / "gold.json");
  auto binaries = Json::array();
  int complete = 0, verified = 0;
  QTemporaryDir temp;
  if (!temp.isValid())
    throw std::runtime_error("Cannot stage replay");
  for (auto &task : recorded.items()) {
    auto id = task["id"].text();
    auto folder = raw / id;
    auto r = read(folder / "receipt.json");
    if (!r.is_object())
      throw std::runtime_error("Missing receipt for " + id);
    ++complete;
    auto bin = folder / "run/project/converter";
    if (!fs::is_regular_file(bin)) {
      if (r["held"].size())
        throw std::runtime_error("Missing previously checked binary " + id);
      continue;
    }
    if (access(bin.c_str(), X_OK))
      continue;
    auto work = fs::path(temp.path().toStdString()) / id;
    fs::create_directory(work);
    auto b = Json::object();
    b.set("id", task["id"]);
    b.set("sha256", Json::string(sha256(read_file(bin, 128 * 1024 * 1024))));
    for (bool held : {false, true}) {
      std::vector<std::string> cmd = {
          "env", "HARD_CASE=" + id,
          (repo / "build/native/brick-end-user-check").string(), bin, work};
      if (held)
        cmd.push_back("held");
      auto exec = Process(cmd).finish(after_ms(55000));
      if (exec.exit_code)
        throw std::runtime_error(id + ": " + exec.err);
      auto bits = scores(Json::parse(exec.out));
      auto expected = held ? r["held"]
                           : delivered_checks(r["checks"],
                                              read(folder / "run/result.json"));
      if ((held || expected.size()) && canonical(bits) != canonical(expected))
        throw std::runtime_error(id + ": changed " +
                                 (held ? "held" : "development") + " verdict");
      b.set(held ? "held" : "development", bits);
    }
    verified += passed(b["held"]) && passed(b["development"]);
    binaries.push(b);
  }
  auto result = Json::object();
  result.set("finished", Json::number(complete));
  result.set("replayed_binaries", Json::number(binaries.size()));
  result.set("passed_all_five", Json::number(verified));
  result.set("binaries", binaries);
  save(out / "replay.json", result.dump() + "\n");
  std::cout << binaries.size() << " binaries replayed, " << verified
            << " passed all five fixtures\n";
}
} // namespace hard_suite
