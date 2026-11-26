// Offline class-balanced multinomial logistic fit on the frozen BGE features.
#include "unllm/symbolic/process.h"
#include <QSaveFile>
#include <QString>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <numeric>
#include <opencv2/core.hpp>
#include <opencv2/core/optim.hpp>
#include <set>
#include <sstream>
#include <zip.h>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
constexpr int width = 384;
void require(bool ok, const std::string &s) {
  if (!ok)
    throw std::runtime_error(s);
}
struct Example {
  std::string text, label;
};
struct Dataset {
  std::vector<Example> rows;
  std::map<std::string, size_t> index;
  std::set<std::string> ambiguous;
  void add(const std::string &text, const std::string &label) {
    require(!text.empty() && text.find('\n') == text.npos,
            "Invalid embedding input");
    auto [it, added] = index.emplace(text, rows.size());
    if (added)
      rows.push_back({text, label});
    else if (rows[it->second].label != label)
      ambiguous.insert(text);
  }
};
void table(Dataset &d, const fs::path &file, const std::set<std::string> &ids) {
  std::istringstream s(read_file(file));
  for (std::string line; std::getline(s, line);) {
    auto pos = line.find('\t');
    require(pos != line.npos && line.find('\t', pos + 1) == line.npos,
            "Bad training row");
    auto id = line.substr(0, pos);
    d.add(line.substr(pos + 1), ids.contains(id) ? id : "-");
  }
}
cv::Mat embed(const std::vector<Example> &rows, const fs::path &bin,
              const fs::path &encoder) {
  Process p({bin, "--embed", encoder}, "", 128 * 1024 * 1024);
  std::string data;
  for (auto &r : rows)
    data += r.text + "\n";
  auto deadline = after_ms(300000);
  p.write(data, deadline);
  auto result = p.finish(deadline);
  require(result.exit_code == 0, result.err);
  cv::Mat matrix(rows.size(), width, CV_64F);
  std::istringstream output(result.out);
  for (int i = 0; i < matrix.rows; ++i) {
    std::string line;
    require(static_cast<bool>(std::getline(output, line)), "Missing embedding");
    auto v = Json::parse(line);
    require(v.is_array() && v.size() == width, "Wrong embedding dimension");
    for (int j = 0; j < width; ++j)
      matrix.at<double>(i, j) = v.at(j).real();
  }
  require(output.peek() == std::char_traits<char>::eof(), "Extra embeddings");
  return matrix;
}
// Write NPY v1 payloads inside a standard deflated ZIP for data-matched
// controls.
std::string npy(std::string dtype, std::string shape, std::string data) {
  std::string h = "{'descr': '" + dtype +
                  "', 'fortran_order': False, 'shape': " + shape + ", }";
  h.append((64 - (10 + h.size() + 1) % 64) % 64, ' ');
  h += '\n';
  require(h.size() < 65536, "NPY header too large");
  return std::string("\x93NUMPY\x01\x00", 8) + char(h.size() % 256) +
         char(h.size() / 256) + h + data;
}
std::string text_array(const std::vector<Example> &rows, bool labels) {
  std::vector<std::u32string> values;
  size_t maxlen = 1;
  for (auto &r : rows) {
    values.push_back(
        QString::fromStdString(labels ? r.label : r.text).toStdU32String());
    maxlen = std::max(maxlen, values.back().size());
  }
  std::string data;
  for (auto &v : values) {
    v.resize(maxlen, 0);
    data.append(reinterpret_cast<const char *>(v.data()), 4 * maxlen);
  }
  return npy("<U" + std::to_string(maxlen),
             "(" + std::to_string(rows.size()) + ",)", data);
}
void reference(const fs::path &path, const cv::Mat &mat,
               const std::vector<Example> &rows, int64_t split) {
  static_assert(std::endian::native == std::endian::little &&
                sizeof(char32_t) == 4);
  std::map<std::string, std::string> files{
      {"vectors.npy", npy("<f8",
                          "(" + std::to_string(mat.rows) + ", " +
                              std::to_string(mat.cols) + ")",
                          std::string(reinterpret_cast<const char *>(mat.data),
                                      mat.total() * mat.elemSize()))},
      {"texts.npy", text_array(rows, false)},
      {"labels.npy", text_array(rows, true)},
      {"split.npy",
       npy("<i8", "()",
           std::string(reinterpret_cast<const char *>(&split), 8))}};
  int code = 0;
  auto raw = zip_open(path.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &code);
  require(raw, "Cannot create reference archive");
  std::unique_ptr<zip_t, decltype(&zip_discard)> z(raw, zip_discard);
  for (auto &[name, value] : files) {
    auto s = zip_source_buffer(raw, value.data(), value.size(), 0);
    require(s, "Cannot allocate ZIP source");
    if (zip_file_add(raw, name.c_str(), s, ZIP_FL_ENC_UTF_8) < 0) {
      zip_source_free(s);
      throw std::runtime_error(zip_strerror(raw));
    }
  }
  require(zip_close(raw) == 0, "Cannot complete reference archive");
  z.release();
}
class Objective final : public cv::MinProblemSolver::Function {
public:
  cv::Mat x;
  std::vector<int> labels, counts;
  int classes;
  Objective(const cv::Mat &features, std::vector<int> y, int n)
      : x(features), labels(std::move(y)), counts(n), classes(n) {
    for (int k : labels)
      ++counts.at(k);
  }
  int getDims() const override { return classes * (width + 1); }
  double calc(const double *w) const override { return evaluate(w, nullptr); }
  void getGradient(const double *w, double *grad) override {
    evaluate(w, grad);
  }
  cv::Mat scores(const cv::Mat &features, const double *weights) const {
    cv::Mat w(classes, width + 1, CV_64F, const_cast<double *>(weights));
    cv::Mat scores;
    cv::gemm(features, w.colRange(0, width), 1, cv::noArray(), 0, scores,
             cv::GEMM_2_T);
    for (int i = 0; i < scores.rows; ++i)
      for (int k = 0; k < classes; ++k)
        scores.at<double>(i, k) += w.at<double>(k, width);
    return scores;
  }

private:
  double evaluate(const double *params, double *grad) const {
    auto s = scores(x, params);
    double loss = 0;
    for (int i = 0; i < x.rows; ++i) {
      auto row = s.ptr<double>(i);
      int y = labels[i];
      double peak = *std::max_element(row, row + classes), truth = row[y],
             sum = 0;
      for (int k = 0; k < classes; ++k) {
        row[k] = std::exp(row[k] - peak);
        sum += row[k];
      }
      double scale = 1.0 / (classes * counts[y]);
      loss += scale * (std::log(sum) + peak - truth);
      if (grad)
        for (int k = 0; k < classes; ++k)
          row[k] = scale * (row[k] / sum - (k == y));
    }
    cv::Mat w(classes, width + 1, CV_64F, const_cast<double *>(params));
    double reg =
        1.0 / (50 * x.rows); // sample weights sum to n; biases are unpenalized.
    loss += 0.5 * reg * cv::norm(w.colRange(0, width), cv::NORM_L2SQR);
    if (grad) {
      cv::Mat g(classes, width + 1, CV_64F, grad), deriv;
      cv::gemm(s, x, 1, w.colRange(0, width), reg, deriv, cv::GEMM_1_T);
      deriv.copyTo(g.colRange(0, width));
      for (int k = 0; k < classes; ++k)
        g.at<double>(k, width) = cv::sum(s.col(k))[0];
    }
    return loss;
  }
};
} // namespace
int main(int argc, char **argv) try {
  require(argc == 6 ||
              (argc == 8 && std::string_view(argv[6]) == "--reference-vectors"),
          "Usage: brick-train CATALOG REVIEWS EMBEDDER ENCODER OUTPUT "
          "[--reference-vectors OUTPUT.npz]");
  fs::path here = BRICK_COMPONENT_DIR;
  auto catalog = Json::parse(read_file(argv[1]));
  Dataset training, validation;
  std::set<std::string> ids;
  for (auto &c : catalog.items()) {
    auto id = required_text(c, "id");
    require(ids.insert(id).second, "Duplicate brick ID");
    training.add(required_text(c, "description"), id);
    for (auto &o : c["outputs"].items())
      training.add(o.text(), id);
  }
  for (auto &r : Json::parse(read_file(argv[2]))["examples"].items())
    training.add(required_text(r, "text"), r["brick"].text("-"));
  table(training, here / "examples.tsv", ids);
  table(validation, here / "validation.tsv", ids);
  require(validation.ambiguous.empty(), "Conflicting validation labels");
  std::vector<Example> inputs;
  std::set<std::string> labels;
  for (auto &r : training.rows)
    if (!training.ambiguous.contains(r.text)) {
      require(!validation.index.contains(r.text), "Train/validation overlap");
      labels.insert(r.label);
      inputs.push_back(r);
    }
  int split = inputs.size();
  std::vector<std::string> classes(labels.begin(), labels.end());
  std::vector<int> y;
  for (auto &r : inputs)
    y.push_back(std::lower_bound(classes.begin(), classes.end(), r.label) -
                classes.begin());
  require(split > 0 && classes.size() >= 2 && !validation.rows.empty(),
          "Insufficient training or validation data");
  inputs.insert(inputs.end(), validation.rows.begin(), validation.rows.end());
  cv::setNumThreads(1);
  auto x = embed(inputs, argv[3], argv[4]);
  if (argc == 8)
    reference(argv[7], x, inputs, split);
  auto fn = cv::makePtr<Objective>(x.rowRange(0, split), y, classes.size());
  auto solver = cv::ConjGradSolver::create(
      fn, cv::TermCriteria(cv::TermCriteria::MAX_ITER | cv::TermCriteria::EPS,
                           2000, 1e-9));
  cv::Mat weights = cv::Mat::zeros(1, fn->getDims(), CV_64F);
  auto result = solver->minimize(weights);
  require(std::isfinite(result) && cv::checkRange(weights),
          "Invalid trained weights");
  auto scores = fn->scores(x.rowRange(split, x.rows), weights.ptr<double>());
  int best = -1, fewest_wrong = 0;
  double margin = 0;
  for (double t : {0., .25, .5, .75, 1., 1.5, 2., 3.}) {
    int correct = 0, wrong = 0;
    for (int i = 0; i < scores.rows; ++i) {
      auto row = scores.ptr<double>(i);
      std::vector<int> order(classes.size());
      std::iota(order.begin(), order.end(), 0);
      std::stable_sort(order.begin(), order.end(),
                       [&](int a, int b) { return row[a] > row[b]; });
      auto predicted =
          row[order[0]] - row[order[1]] >= t ? classes[order[0]] : "-";
      bool hit = predicted == inputs[split + i].label;
      correct += hit;
      wrong += !hit && predicted != "-";
    }
    if (correct > best || (correct == best && wrong < fewest_wrong)) {
      best = correct;
      fewest_wrong = wrong;
      margin = t;
    }
  }
  auto o = Json::object(), catalog_ids = Json::array(), heads = Json::array();
  for (auto &id : ids)
    catalog_ids.push(Json::string(id));
  o.set("format", Json::number(1));
  o.set("catalog", catalog_ids);
  o.set("margin", Json::real(margin));
  o.set("training_rows", Json::number(split));
  o.set("validation_rows", Json::number(scores.rows));
  o.set("validation_correct", Json::number(best));
  o.set("optimizer", Json::string("OpenCV " CV_VERSION " conjugate gradient"));
  std::cout << o.dump() << '\n';
  for (size_t i = 0; i < classes.size(); ++i) {
    auto head = Json::object(), v = Json::array();
    auto w = weights.ptr<double>() + i * (width + 1);
    for (int j = 0; j < width; ++j)
      v.push(Json::real(w[j]));
    head.set("id", Json::string(classes[i]));
    head.set("bias", Json::real(w[width]));
    head.set("weights", v);
    heads.push(head);
  }
  o.set("heads", heads);
  auto body = o.dump() + "\n";
  QSaveFile dest(QString::fromLocal8Bit(argv[5]));
  require(dest.open(QIODevice::WriteOnly) &&
              dest.write(body.data(), body.size()) ==
                  static_cast<qint64>(body.size()) &&
              dest.commit(),
          "Cannot save model");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
