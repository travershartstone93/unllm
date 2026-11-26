// Independent B25 file conversion and ledger acceptance.
#include "unllm/symbolic/process.h"
#include <QImageReader>
#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <cairo-pdf.h>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
using namespace unllm::native;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;
namespace {
void require(bool ok, const std::string &why) {
  if (!ok)
    throw std::runtime_error(why);
}
struct Suite {
  std::string name;
  fs::path bin, root, fixtures;
  Json checks = Json::object();
  template <class F> void record(const std::string &label, F fn) {
    auto v = Json::object();
    try {
      fn();
      v.set("pass_", Json::boolean(true));
    } catch (const std::exception &e) {
      v.set("pass_", Json::boolean(false));
      v.set("detail", Json::string(std::string(e.what()).substr(0, 400)));
    }
    checks.set(label, v);
  }
  int invoke(const fs::path &source, const fs::path &dest,
             const Args &outputs) {
    require(fs::create_directory(dest), "fixture path exists");
    Args cmd = {"bwrap",         "--die-with-parent",
                "--unshare-all", "--clearenv",
                "--setenv",      "PATH",
                "/usr/bin",      "--setenv",
                "LANG",          "C.UTF-8",
                "--setenv",      "HOME",
                "/tmp",          "--ro-bind",
                "/usr",          "/usr",
                "--symlink",     "usr/lib",
                "/lib",          "--symlink",
                "usr/lib",       "/lib64",
                "--symlink",     "usr/bin",
                "/bin",          "--proc",
                "/proc",         "--dev",
                "/dev",          "--tmpfs",
                "/tmp",          "--dir",
                "/in",           "--ro-bind",
                "/etc/fonts",    "/etc/fonts"};
    auto src = "/in/" + source.filename().string();
    if (fs::exists(source))
      cmd.insert(cmd.end(), {"--ro-bind", source, src});
    cmd.insert(cmd.end(), {"--bind", dest, "/out", "--chdir", "/out",
                           "--ro-bind", bin, "/converter", "/converter", src});
    for (auto &out : outputs) {
      if (out == "images")
        fs::create_directory(dest / out);
      cmd.push_back("/out/" + out);
    }
    auto p = Process(cmd).finish(after_ms(20000));
    require(p.exit_code >= 0 && p.exit_code < 126 &&
                !p.err.starts_with("bwrap:"),
            "abnormal program or sandbox exit");
    return p.exit_code;
  }
  QImage image(const fs::path &file, const QByteArray &format = {}) {
    require(fs::is_regular_file(fs::symlink_status(file)),
            "missing regular image");
    QImageReader r(QString::fromStdString(file));
    r.setDecideFormatFromContent(true);
    if (!format.isEmpty())
      require(r.format().toLower() == format, "wrong encoding");
    auto i = r.read().convertToFormat(QImage::Format_RGB888);
    require(!i.isNull(), "invalid image");
    return i;
  }
  void pixels(const QImage &a, const QImage &b) {
    require(a.size() == b.size(), "wrong dimensions");
    std::array<int64_t, 3> errors{};
    for (int y = 0; y < a.height(); ++y)
      for (int x = 0; x < a.width() * 3; ++x)
        errors[x % 3] +=
            std::abs(int(a.constScanLine(y)[x]) - int(b.constScanLine(y)[x]));
    require(*std::max_element(errors.begin(), errors.end()) <
                4LL * a.width() * a.height(),
            "channel mean error exceeds tolerance");
  }
  Args ppm() {
    Args outputs = {"output.ppm"};
    for (std::string label : {"wide source", "upright"})
      record(label, [&] {
        auto src = fixtures / (label + ".jpg"), dest = root / label;
        require(!invoke(src, dest, outputs), "conversion failed");
        auto file = dest / outputs[0];
        require(fs::is_regular_file(fs::symlink_status(file)) &&
                    read_file(file).starts_with("P6"),
                "expected binary P6");
        auto original = image(src);
        pixels(image(file),
               name == "mirror" ? original.flipped(Qt::Horizontal) : original);
      });
    return outputs;
  }
  Args textstats() {
    Args outputs = {"output.txt", "counts.json"};
    auto pdf = root / "repeated words.pdf";
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create(pdf.c_str(), 400, 400), cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> pen(
        cairo_create(surface.get()), cairo_destroy);
    for (auto line : {"One, ONE red-blue.", "Red! one 42 blue."}) {
      cairo_move_to(pen.get(), 20, 75);
      cairo_show_text(pen.get(), line);
      cairo_show_page(pen.get());
    }
    cairo_surface_finish(surface.get());
    require(cairo_status(pen.get()) == CAIRO_STATUS_SUCCESS &&
                cairo_surface_status(surface.get()) == CAIRO_STATUS_SUCCESS,
            "cannot create PDF fixture");
    const std::map<fs::path, QString> cases = {
        {pdf, "One, ONE red-blue. Red! one 42 blue."},
        {fixtures / "image-only.pdf", ""},
        {fixtures / "mixed pages.pdf", "ORCHARD FIRST RIVER SECOND"}};
    for (auto &[src, want] : cases)
      record(src.filename(), [&] {
        auto dest = root / src.stem();
        require(!invoke(src, dest, outputs), "conversion failed");
        for (auto &key : outputs)
          require(fs::is_regular_file(fs::symlink_status(dest / key)),
                  "missing regular output");
        require(
            QString::fromStdString(read_file(dest / outputs[0])).simplified() ==
                want.simplified(),
            "wrong text or order");
        auto matches = QRegularExpression("[a-z]+").globalMatch(want.toLower());
        std::map<std::string, int> counts;
        while (matches.hasNext())
          ++counts[matches.next().captured().toStdString()];
        auto expected = Json::object();
        for (auto &[k, n] : counts)
          expected.set(k, Json::number(n));
        require(canonical(Json::parse(read_file(dest / outputs[1]))) ==
                    canonical(expected),
                "wrong counts");
      });
    return outputs;
  }
  Args pages() {
    Args outputs = {"images"};
    for (auto [label, n] :
         {std::pair{"mixed pages", 2}, std::pair{"text-only", 1},
          std::pair{"image-only", 1}}) {
      auto src = fixtures / (std::string(label) + ".pdf"),
           prefix = root / ("reference-" + std::string(label));
      auto p = Process({"pdftoppm", "-r", "72", "-png", src, prefix})
                   .finish(after_ms(20000));
      require(!p.exit_code, "invalid reference render");
      for (int i = 1; i <= n; ++i)
        require(fs::is_regular_file(prefix.string() + "-" + std::to_string(i) +
                                    ".png"),
                "missing reference page");
      require(
          !fs::exists(prefix.string() + "-" + std::to_string(n + 1) + ".png"),
          "wrong reference count");
      record(label, [&] {
        auto dest = root / label;
        require(!invoke(src, dest, outputs), "rendering failed");
        require(fs::is_directory(fs::symlink_status(dest / "images")) &&
                    std::distance(fs::directory_iterator(dest / "images"),
                                  fs::directory_iterator()) == n,
                "wrong page count");
        for (int i = 1; i <= n; ++i)
          pixels(image(dest / "images" / ("page-" + std::to_string(i) + ".jpg"),
                       "jpeg"),
                 image(prefix.string() + "-" + std::to_string(i) + ".png"));
      });
    }
    return outputs;
  }
  Args ledger() {
    Args outputs = {"result.json"};
    auto cases =
        Json::parse(read_file(fs::path(STRESS_DIR) / "ledger-fixtures.json"));
    for (auto &[label, pair] : cases.members())
      record(label, [&] {
        auto src = root / (label + ".txt"), dest = root / label;
        std::ofstream f(src);
        f.exceptions(std::ios::failbit | std::ios::badbit);
        f << pair.at(0).text();
        f.close();
        int rc = invoke(src, dest, outputs);
        auto path = dest / outputs[0];
        auto want = pair.at(1);
        if (want.null())
          require(rc != 0 && !fs::exists(path),
                  "invalid input accepted or output left behind");
        else
          require(rc == 0 && fs::is_regular_file(fs::symlink_status(path)) &&
                      canonical(Json::parse(read_file(path))) ==
                          canonical(want),
                  "wrong totals or valid input rejected");
      });
    return outputs;
  }
};
} // namespace
int main(int argc, char **argv) try {
  require(argc == 3 && getenv("STRESS_CASE"),
          "Set STRESS_CASE and pass PROGRAM OUTPUT_DIR");
  fs::path corpus = getenv("CORPUS_ROOT")
                        ? getenv("CORPUS_ROOT")
                        : "/run/media/whisper/UNLLM_CORPUS/unllm";
  Suite s{getenv("STRESS_CASE"), fs::canonical(argv[1]), fs::canonical(argv[2]),
          corpus / "experiments/boilerplate-B16/fixtures"};
  Args outputs;
  if (s.name == "plain" || s.name == "mirror")
    outputs = s.ppm();
  else if (s.name == "textstats")
    outputs = s.textstats();
  else if (s.name == "pages")
    outputs = s.pages();
  else if (s.name == "ledger")
    outputs = s.ledger();
  else if (s.name == "clarify")
    s.record("clarification before build", [] {
      throw std::runtime_error("construction attempted before user choice");
    });
  else
    throw std::runtime_error("Unknown suite");
  if (!outputs.empty())
    s.record("missing input", [&] {
      require(
          s.invoke(s.root / "does not exist", s.root / "missing", outputs) != 0,
          "missing input accepted");
    });
  auto out = Json::object();
  out.set("checks", s.checks);
  std::cout << out.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
