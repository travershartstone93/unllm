// Verify actual planner emissions through independently frozen operation
// examples.
#include "unllm/symbolic/process.h"
#include <QByteArray>
#include <QTemporaryDir>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
using namespace unllm::native;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;
namespace {
void require(bool ok, const std::string &why) {
  if (!ok)
    throw std::runtime_error(why);
}
void write(const fs::path &p, const std::string &s) {
  std::ofstream f(p, std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f << s;
  f.close();
}
std::string run(const Args &args, int timeout = 120000) {
  auto p = Process(args).finish(after_ms(timeout));
  require(p.exit_code == 0, args.front() + ": " + p.err);
  return p.out;
}
std::string bytes(const std::string &hex) {
  auto decoded = QByteArray::fromHex(QByteArray::fromStdString(hex));
  require(decoded.toHex().toStdString() == hex, "Invalid fixture bytes");
  return decoded.toStdString();
}
void fixtures(const fs::path &work, const Json &data) {
  for (auto &[key, value] : data["files_hex"].members())
    write(work / key, bytes(value.text()));
  fs::create_directories(work / "directory/sub");
  write(work / "directory/a.txt", "");
  write(work / "directory/sub/b.c", "");
  fs::create_symlink("sub", work / "directory/alias");
}
std::vector<std::string> words(const std::string &input) {
  std::istringstream stream(input);
  std::vector<std::string> out;
  for (std::string w; stream >> w;)
    out.push_back(w);
  return out;
}
const fs::path repo = UNLLM_SOURCE_DIR;
std::string configured(const char *env, const char *name) {
  if (auto p = getenv(env); p && *p)
    return p;
  return (repo / "build/native" / name).string();
}
struct ClientGroup {
  std::set<std::string> headers, packages;
  auto operator<=>(const ClientGroup &) const = default;
};
using Clients = std::map<std::string, std::string>;
Clients build(const fs::path &w, const fs::path &bundle, const Json &cases,
              const Json &cards) {
  write(w / "picks", "[]");
  write(w / "route", R"({"rows":[{"role":"r","bound":false}]})");
  std::map<std::string, Json> by_id;
  std::map<ClientGroup, Args> units;
  std::set<std::string> operations;
  for (auto &c : cards.items())
    by_id.emplace(required_text(c, "id"), c);
  for (auto &c : cards.items()) {
    if (!c.contains("operation"))
      continue;
    auto name = required_text(c, "operation");
    require(!name.empty() && name.find_first_not_of(
                                 "abcdefghijklmnopqrstuvwxyz0123456789_") ==
                                 std::string::npos,
            "Invalid operation name");
    require(cases.contains(name) && operations.insert(name).second,
            "Unknown or duplicate operation " + name);
    auto test = cases[name];
    auto spec = Json::parse(
        R"({"roles":[{"id":"r","content":"whole","multiple":false}]})");
    spec.set("input_type", test["input_type"]);
    spec["roles"].at(0).set("output_type", test["output_type"]);
    write(w / "spec", spec.dump());
    auto req = Json::parse(R"({"r":{"uncovered":[]}})");
    req["r"].set("outcome", Json::string(name));
    req["r"].set("parameters", test["params"]);
    write(w / "req", req.dump());
    auto result = Json::parse(
        run({configured("BRICK_PROVIDER_PLANNER", "brick-provider-plan"), repo,
             configured("BRICK_LOGIC_WORKER", "unllm_logic_worker"),
             bundle / "providers/contracts.json", bundle / "components.json",
             w / "picks", w / "spec", w / "route", w / "req"}));
    require(result["gaps"].is_object() && !result["gaps"].size() &&
                result["providers"].size() == 1,
            name + ": incomplete provider result");
    auto p = result["providers"].at(0);
    require(p["status"].text() == "complete" && p["typed_gaps"].is_array() &&
                !p["typed_gaps"].size(),
            name + ": typed gap");
    bool selected = false;
    ClientGroup group;
    for (auto &b : p["bricks"].items()) {
      auto id = b.text();
      selected |= id == c["id"].text();
      for (auto &pkg : by_id.at(id)["packages"].items())
        group.packages.insert(pkg.text());
    }
    require(selected, name + ": expected brick was not selected");
    for (auto &h : p["headers"].items())
      group.headers.insert(h.text());
    auto source = required_text(p, "source");
    auto pos = source.find("void component_0(");
    require(pos != source.npos, "Missing generated entry point");
    source.replace(pos, 17, "void run_" + name + "(");
    write(w / (name + ".hpp"), source);
    units[group].push_back(name);
  }
  Clients clients;
  unsigned index = 0;
  for (auto &[group, names] : units) {
    auto client = "client-" + std::to_string(++index);
    std::ostringstream main;
    for (auto &name : names)
      main << "#include \"" << name << ".hpp\"\n";
    main << "int main(int argc,char**argv) try { if(argc!=4)return 2; "
            "std::string op=argv[1];\n";
    for (auto &name : names) {
      main << "if(op==\"" << name << "\"){run_" << name
           << "(argv[2],argv[3]);return 0;}\n";
      clients.emplace(name, client);
    }
    main << "return 3;} catch(const std::exception&){return 1;}\n";
    write(w / "main.cpp", main.str());
    Args cc = {"c++",
               "-std=c++17",
               "-fPIC",
               "-O1",
               "-I" + (bundle / "headers").string(),
               "-I" + (bundle / "providers").string(),
               w / "main.cpp",
               "-o",
               w / client};
    if (!group.packages.empty()) {
      Args pc = {"pkg-config", "--cflags", "--libs"};
      pc.insert(pc.end(), group.packages.begin(), group.packages.end());
      auto flags = words(run(pc));
      cc.insert(cc.end(), flags.begin(), flags.end());
    }
    run(cc);
  }
  return clients;
}
// Use independent format readers. Do not run an input-provided executable.
void verify_output(const fs::path &output, const Json &test, const Json &data) {
  require(!fs::is_symlink(output) && fs::is_regular_file(output),
          "Missing regular output");
  if (test.contains("expected")) {
    auto observed = Json::parse(read_file(output));
    require(canonical(observed) == canonical(test["expected"]),
            "Unexpected JSON output");
    return;
  }
  auto name = required_text(test, "check");
  auto binary = bytes(data["files_hex"]["binary"].text());
  if (name == "database_backup" || name == "store_text_rows") {
    bool backup = name == "database_backup";
    auto rows = run({"sqlite3", "-readonly", "-json", output,
                     backup ? "SELECT label AS s FROM song ORDER BY rowid"
                            : "SELECT value AS s FROM lines ORDER BY rowid"});
    auto values = Json::array();
    for (auto &r : Json::parse(rows).items())
      values.push(r["s"]);
    auto expected = Json::parse(
        backup ? R"(["b","a"])" : R"([" b ","","frog","frog","á.c","frog"])");
    require(canonical(expected) == canonical(values),
            "Unexpected database rows");
  } else if (name == "pack_zip" || name == "pack_tar") {
    auto kind = read_file(output);
    if (name == "pack_zip")
      require(kind.starts_with("PK\003\004"), "Expected ZIP header");
    else
      require(kind.size() >= 512 && kind.compare(257, 5, "ustar") == 0,
              "Expected tar header");
    require(run({"bsdtar", "-tf", output}) == "binary\n" &&
                run({"bsdtar", "-xOf", output, "binary"}) == binary,
            "Incorrect archive contents");
  } else if (name == "archive_member_bytes")
    require(read_file(output) == binary, "Incorrect member bytes");
  else if (name == "gzip_compress")
    require(run({"gzip", "-dc", output}) == binary,
            "Incorrect decompressed bytes");
  else if (name == "archive_format") {
    auto fmt = Json::parse(read_file(output)).at(0).text();
    std::transform(fmt.begin(), fmt.end(), fmt.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    require(fmt.find("tar") != fmt.npos, "Unexpected archive format");
  } else
    throw std::runtime_error("No independent verifier for " + name);
}
int execute(const fs::path &w, const std::string &client,
            const std::string &name, const std::string &src,
            const std::string &out) {
  return Process({"bwrap",
                  "--die-with-parent",
                  "--unshare-all",
                  "--ro-bind",
                  "/usr",
                  "/usr",
                  "--symlink",
                  "usr/lib",
                  "/lib",
                  "--symlink",
                  "usr/lib",
                  "/lib64",
                  "--bind",
                  w,
                  "/work",
                  "--chdir",
                  "/work",
                  "/work/" + client,
                  name,
                  src,
                  out})
      .finish(after_ms(15000))
      .exit_code;
}
} // namespace
int main(int argc, char **argv) try {
  require(argc == 2, "Usage: brick-operation-check STAGED_BUNDLE");
  auto bundle = fs::canonical(argv[1]);
  auto data = Json::parse(
      read_file(fs::path(BRICK_FORMAT_DIR) / "behavior-fixtures.json"));
  QTemporaryDir tmp;
  require(tmp.isValid(), "Cannot create verifier directory");
  fs::path w = tmp.path().toStdString();
  auto clients = build(w, bundle, data["cases"],
                       Json::parse(read_file(bundle / "components.json")));
  fixtures(w, data);
  for (auto &[name, client] : clients) {
    auto test = data["cases"][name];
    require(execute(w, client, name, test["source"].text(), "out-" + name) == 0,
            name + ": execution failed");
    try {
      verify_output(w / ("out-" + name), test, data);
    } catch (const std::exception &e) {
      throw std::runtime_error(name + ": " + e.what());
    }
    require(execute(w, client, name, "absent", "failure") == 1,
            name + ": missing input accepted");
    if (name == "line_xxh32" || name == "line_xml_escape") {
      for (std::string input : {"", "\n"}) {
        write(w / "edge", input);
        require(execute(w, client, name, "edge", "edge-out") == 0,
                name + ": edge failed");
        auto expected = Json::array();
        if (!input.empty())
          expected.push(name == "line_xxh32" ? Json::number(0x02cc5d05)
                                             : Json::string(""));
        require(canonical(Json::parse(read_file(w / "edge-out"))) ==
                    canonical(expected),
                name + ": incorrect blank/empty result");
      }
      require(execute(w, client, name, "edge", "directory") == 1,
              name + ": directory destination accepted");
    }
    if (name == "line_xml_escape") {
      write(w / "nul", std::string("valid prefix\nabc\0def\n", 21));
      write(w / "existing", "keep existing output");
      require(execute(w, client, name, "nul", "existing") == 1 &&
                  read_file(w / "existing") == "keep existing output",
              "XML NUL must preserve destination");
    }
    Args bad;
    if (name == "named_sets")
      bad = {R"({"x":"scalar"})", R"({"x":[1]})", R"({"x":[]} trailing)", "[]"};
    if (name == "nested_lists")
      bad = {R"([["x"],42])"};
    for (auto &s : bad) {
      write(w / "bad", s);
      require(execute(w, client, name, "bad", "bad-out") == 1,
              name + ": malformed input accepted");
    }
  }
  std::cout << clients.size()
            << " emitted operations passed behavior and missing-input checks; "
               "applicable edge controls passed.\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
