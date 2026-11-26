// Domain acceptance compares the emitted program with independent frozen
// input/output pairs.
#include "unllm/symbolic/process.h"
#include <QByteArray>
#include <fstream>
#include <iostream>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
using Args = std::vector<std::string>;
void require(bool ok, const std::string &reason) {
  if (!ok)
    throw std::runtime_error(reason);
}
void write(const fs::path &p, const std::string &s) {
  std::ofstream f(p, std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f << s;
  f.close();
}
int execute(const Args &mounts, const Args &cmd) {
  Args args = {"bwrap",         "--die-with-parent",
               "--unshare-all", "--clearenv",
               "--setenv",      "PATH",
               "/usr/bin",      "--setenv",
               "HOME",          "/tmp",
               "--ro-bind",     "/usr",
               "/usr",          "--symlink",
               "usr/lib",       "/lib",
               "--symlink",     "usr/lib",
               "/lib64",        "--symlink",
               "usr/bin",       "/bin",
               "--proc",        "/proc",
               "--dev",         "/dev",
               "--tmpfs",       "/tmp",
               "--dir",         "/in"};
  args.insert(args.end(), mounts.begin(), mounts.end());
  args.insert(args.end(), {"--chdir", "/out", "--"});
  args.insert(args.end(), cmd.begin(), cmd.end());
  auto p = Process(args).finish(after_ms(25000));
  require(p.exit_code >= 0 && p.exit_code < 126 && !p.err.starts_with("bwrap:"),
          "abnormal program or sandbox exit");
  return p.exit_code;
}
std::string unhex(const Json &v) {
  return QByteArray::fromHex(QByteArray::fromStdString(v.text())).toStdString();
}
} // namespace
int main(int argc, char **argv) try {
  require(argc == 3 && getenv("DOMAIN_CASE"),
          "Set DOMAIN_CASE and pass PROGRAM OUTPUT_DIRECTORY");
  auto program = fs::canonical(argv[1]), work = fs::canonical(argv[2]);
  fs::path suite = CROSS_DOMAIN_DIR;
  std::string domain = getenv("DOMAIN_CASE");
  auto checks = Json::object();
  auto record = [&](std::string name, auto fn) {
    auto verdict = Json::object();
    try {
      fn();
      verdict.set("pass_", Json::boolean(true));
    } catch (const std::exception &e) {
      verdict.set("pass_", Json::boolean(false));
      verdict.set("detail", Json::string(e.what()));
    }
    checks.set(name, verdict);
  };
  if (domain == "queue")
    record("compile and exercise standalone header", [&] {
      require(fs::is_regular_file(program.parent_path() / "waitlist.hpp"),
              "requested header missing from delivered project");
      Args m = {"--ro-bind",
                program.parent_path(),
                "/project",
                "--ro-bind",
                suite / "waitlist-test.cpp",
                "/in/test.cpp",
                "--bind",
                work,
                "/out"};
      require(execute(m, {"c++", "-std=c++17", "-I/project", "/in/test.cpp",
                          "-o", "/out/client"}) == 0,
              "independent C++ caller failed to compile or link");
      require(execute(m, {"/out/client"}) == 0,
              "independent caller observed wrong behavior");
    });
  else {
    bool bytes = domain == "gzip";
    auto rows = bytes ? Json::parse(read_file(suite / "gzip-fixtures.json"))
                      : Json::parse(read_file(suite / "fixtures.json"))[domain];
    require(rows.is_array(), "Unknown domain " + domain);
    rows.push(Json::parse(R"(["missing-input",null,null])"));
    for (auto &row : rows.items()) {
      auto label = row.at(0).text();
      record(label, [&] {
        auto dest = work / label;
        require(fs::create_directory(dest), "fixture directory exists");
        auto data = row.at(1), want = row.at(2);
        Args m = {"--ro-bind", program, "/program", "--bind", dest, "/out"};
        if (!data.null()) {
          auto src = work / (label + ".input");
          write(src, bytes ? unhex(data) : data.text());
          m.insert(m.end(), {"--ro-bind", src, "/in/source with spaces"});
        }
        auto rc =
            execute(m, {"/program", "/in/source with spaces", "/out/result"});
        auto out = dest / "result";
        if (want.null()) {
          require(rc != 0, "invalid input accepted");
          if (domain == "build" && !data.null())
            require(!fs::exists(out), "invalid graph published an output");
        } else {
          require(rc == 0, "valid input rejected");
          require(fs::is_regular_file(out) && !fs::is_symlink(out),
                  "missing regular output");
          if (bytes)
            require(read_file(out) == unhex(want),
                    "incorrect decompressed bytes");
          else
            require(canonical(Json::parse(read_file(out))) == canonical(want),
                    "incorrect JSON value, order, or element type");
        }
      });
    }
  }
  auto result = Json::object();
  result.set("checks", checks);
  std::cout << result.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
