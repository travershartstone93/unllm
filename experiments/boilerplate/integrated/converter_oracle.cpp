// B16 black-box converter checks. Fixtures and expected images belong to the
// evaluator.
#include "unllm/symbolic/process.h"
#include <QImageReader>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>
namespace fs = std::filesystem;
using namespace unllm::native;
namespace {
void check(bool ok, const std::string &reason) {
  if (!ok)
    throw std::runtime_error(reason);
}
QImage image(const fs::path &p, bool jpeg = false) {
  QImageReader reader(QString::fromStdString(p));
  reader.setDecideFormatFromContent(true);
  if (jpeg)
    check(reader.format().toLower() == "jpeg", "Expected JPEG content");
  auto im = reader.read();
  check(!im.isNull(), "Invalid image " + p.filename().string());
  return im.convertToFormat(QImage::Format_RGB888);
}
double difference(const QImage &a, const QImage &b) {
  if (a.size() != b.size())
    return 1000;
  uint64_t sum = 0;
  for (int y = 0; y < a.height(); ++y) {
    auto left = a.constScanLine(y), right = b.constScanLine(y);
    for (int x = 0; x < 3 * a.width(); ++x)
      sum += std::abs(int(left[x]) - int(right[x]));
  }
  return double(sum) / (3.0 * a.width() * a.height());
}
std::vector<std::string> words(const std::string &s) {
  std::istringstream in(s);
  std::vector<std::string> result;
  for (std::string t; in >> t;)
    result.push_back(t);
  return result;
}
struct Suite {
  fs::path fixtures, program, out;
  Json executions = Json::array(), checks = Json::object();
  int invoke(const std::vector<std::string> &args) {
    std::vector<std::string> cmd = {"bwrap",
                                    "--die-with-parent",
                                    "--unshare-all",
                                    "--clearenv",
                                    "--setenv",
                                    "PATH",
                                    "/usr/bin",
                                    "--setenv",
                                    "HOME",
                                    "/tmp",
                                    "--setenv",
                                    "LANG",
                                    "C.UTF-8",
                                    "--setenv",
                                    "QT_QPA_PLATFORM",
                                    "offscreen",
                                    "--ro-bind",
                                    "/usr",
                                    "/usr",
                                    "--symlink",
                                    "usr/bin",
                                    "/bin",
                                    "--symlink",
                                    "usr/lib",
                                    "/lib",
                                    "--symlink",
                                    "usr/lib",
                                    "/lib64",
                                    "--proc",
                                    "/proc",
                                    "--dev",
                                    "/dev",
                                    "--tmpfs",
                                    "/tmp",
                                    "--dir",
                                    "/etc"};
    for (auto name : {"fonts", "ImageMagick-7", "ghostscript"}) {
      auto dir = fs::path("/etc") / name;
      if (fs::exists(dir))
        cmd.insert(cmd.end(), {"--ro-bind", dir, dir});
    }
    cmd.insert(cmd.end(), {"--ro-bind", fixtures, "/in", "--ro-bind", program,
                           "/converter", "--bind", out, "/out", "--chdir",
                           "/out", "/converter"});
    cmd.insert(cmd.end(), args.begin(), args.end());
    auto p = Process(cmd).finish(after_ms(30000));
    auto row = Json::object(), params = Json::array();
    for (auto &a : args)
      params.push(Json::string(a));
    row.set("args", params);
    row.set("rc", Json::number(p.exit_code));
    row.set("output", Json::string((p.out + p.err).substr(0, 900)));
    executions.push(row);
    return p.exit_code;
  }
  template <class F> void test(const std::string &name, F assess) {
    auto check = Json::object();
    try {
      assess(check);
      check.set("pass_", Json::boolean(true));
    } catch (const std::exception &e) {
      check.set("pass_", Json::boolean(false));
      check.set("error", Json::string(e.what()));
    }
    checks.set(name, check);
  }
  void from_jpg(const std::string &name, Json &result) {
    auto pdf = out / (name + ".pdf");
    check(invoke({"/in/" + name + ".jpg", "/out/" + name + ".pdf"}) == 0,
          "Conversion failed");
    auto original = image(fixtures / (name + ".jpg"));
    std::ifstream input(pdf, std::ios::binary);
    char magic[4]{};
    check(input.read(magic, 4) && std::string_view(magic, 4) == "%PDF",
          "Missing PDF header");
    auto info = Process({"pdfinfo", pdf}).finish(after_ms(30000));
    auto s = QString::fromStdString(info.out);
    auto size =
        QRegularExpression(R"(Page size:\s*([\d.]+) x ([\d.]+))").match(s);
    check(!info.exit_code && size.hasMatch() &&
              QRegularExpression(R"(Pages:\s+1\b)").match(s).hasMatch(),
          "Invalid page count or size");
    auto aspect = size.captured(1).toDouble() / size.captured(2).toDouble();
    check(std::abs(aspect * original.height() / original.width() - 1) < .03,
          "Image aspect ratio");
    auto prefix = out / ("check-" + name);
    auto render =
        Process({"pdftoppm", "-scale-to-x", std::to_string(original.width()),
                 "-scale-to-y", std::to_string(original.height()),
                 "-singlefile", "-png", pdf, prefix})
            .finish(after_ms(30000));
    check(render.exit_code == 0, "Cannot render PDF");
    auto mae = difference(original, image(prefix.string() + ".png"));
    check(mae < 12, "Rendered pixel difference");
    result.set("pixel_mae", Json::real(std::round(mae * 100) / 100));
  }
  void from_pdf(const std::string &name, const std::string &text,
                Json &result) {
    const auto txt = name + ".txt", pics = name + " pictures";
    fs::create_directory(out / pics);
    check(invoke({"/in/" + name + ".pdf", "/out/" + txt, "/out/" + pics}) == 0,
          "Extraction failed");
    check(words(read_file(out / txt)) == words(text), "Incorrect text");
    std::vector<QImage> refs, got;
    for (auto &p : fs::directory_iterator(fixtures)) {
      if (p.path().filename().string().starts_with(name + "-") &&
          p.path().extension() == ".png")
        refs.push_back(image(p.path()));
    }
    for (auto &p : fs::recursive_directory_iterator(out / pics)) {
      check(!p.is_symlink(), "Unexpected symlink");
      if (!p.is_regular_file())
        continue;
      auto ext = QString::fromStdString(p.path().extension()).toLower();
      check(ext == ".jpg" || ext == ".jpeg", "Incorrect image suffix");
      check(got.size() < refs.size(), "Too many output images");
      got.push_back(image(p.path(), true));
    }
    check(got.size() == refs.size(), "Wrong image count");
    std::vector<std::size_t> order(got.size());
    std::iota(order.begin(), order.end(), 0);
    double best = 1000;
    do {
      double worst = 0;
      for (std::size_t i = 0; i < refs.size(); ++i)
        worst = std::max(worst, difference(refs[i], got[order[i]]));
      best = std::min(best, worst);
    } while (std::next_permutation(order.begin(), order.end()));
    check(best < 10, "Picture dimensions or pixel difference");
    result.set("pictures", Json::number(got.size()));
    result.set("pixel_mae", Json::real(std::round(best * 100) / 100));
  }
};
} // namespace
int main(int argc, char **argv) try {
  if (argc != 5)
    throw std::runtime_error(
        "Usage: brick-converter-check A|B FIXTURES PROGRAM FRESH_CHECK_DIR");
  bool jpg = std::string_view(argv[1]) == "A";
  check(jpg || std::string_view(argv[1]) == "B", "Unknown suite");
  Suite suite{fs::canonical(argv[2]), fs::canonical(argv[3]),
              fs::absolute(argv[4])};
  check(fs::create_directories(suite.out), "Check output already exists");
  if (jpg)
    for (auto name : {"wide source", "upright"})
      suite.test(name, [&](Json &r) { suite.from_jpg(name, r); });
  else
    for (auto [name, text] :
         {std::pair{"mixed pages", "ORCHARD FIRST RIVER SECOND"},
          std::pair{"single-page", "LANTERN ONLY"},
          std::pair{"text-only", "TEXT WITHOUT PICTURES"},
          std::pair{"image-only", ""}})
      suite.test(name, [&](Json &r) { suite.from_pdf(name, text, r); });
  suite.test("missing input rejected", [&](Json &) {
    check(suite.invoke(jpg ? std::vector<std::string>{"/in/nonexistent.jpg",
                                                      "/out/bad.pdf"}
                           : std::vector<std::string>{"/in/nonexistent.pdf",
                                                      "/out/bad.txt",
                                                      "/out/bad-images"}) != 0,
          "Missing input accepted");
  });
  auto report = Json::object();
  report.set("binary_sha256",
             Json::string(sha256(read_file(suite.program, 128 * 1024 * 1024))));
  report.set("checks", suite.checks);
  report.set("executions", suite.executions);
  std::ofstream saved(suite.out / "report.json");
  saved.exceptions(std::ios::badbit | std::ios::failbit);
  saved << report.dump() << '\n';
  saved.close();
  std::cout << report.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
