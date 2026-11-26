// Fit an empty UNLPQ1 index using independently supplied, normalized passage
// embeddings.
#include "unllm/symbolic/common.h"
#include <QSaveFile>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <opencv2/core.hpp>
using namespace unllm::native;
namespace fs = std::filesystem;
namespace {
void require(bool b, const char *why) {
  if (!b)
    throw std::runtime_error(why);
}
cv::Mat cluster(const cv::Mat &sample, int count) {
  cv::Mat labels, centres;
  cv::kmeans(sample, count, labels,
             {cv::TermCriteria::COUNT | cv::TermCriteria::EPS, 25, 1e-5}, 1,
             cv::KMEANS_PP_CENTERS, centres);
  return centres;
}
} // namespace
int main(int argc, char **argv) try {
  require(argc == 5, "Usage: unllm_pack_codebooks EMBEDDINGS.jsonl NEW.unlpq "
                     "COARSE_LISTS PQ_SUBVECTORS");
  const fs::path output = argv[2];
  require(!fs::exists(output), "Choose a fresh output index");
  const auto lists = std::stoi(argv[3]), parts = std::stoi(argv[4]);
  require(lists > 0 && parts > 0, "Expected positive codebook dimensions");
  std::ifstream source(argv[1]);
  require(bool(source), "Cannot open embeddings");
  cv::Mat sample;
  for (std::string line; std::getline(source, line);) {
    auto vec = Json::parse(line);
    require(vec.is_array() && vec.size() > 0 && vec.size() <= 16384,
            "Invalid embedding shape");
    require(sample.empty() || static_cast<size_t>(sample.cols) == vec.size(),
            "Embedding dimensions disagree");
    cv::Mat row(1, vec.size(), CV_32F);
    for (int i = 0; i < row.cols; ++i) {
      auto value = vec.at(i);
      require(value.is_number(), "Embedding must be numeric");
      row.at<float>(0, i) = value.real();
    }
    double norm = cv::norm(row);
    require(std::isfinite(norm) && norm > 0, "Invalid embedding norm");
    row /= norm;
    sample.push_back(row);
  }
  require(!source.bad() && sample.rows >= std::max(256, lists) &&
              sample.cols % parts == 0,
          "Need at least 256 samples, enough rows per coarse list, and equal "
          "subvector dimensions");
  cv::setNumThreads(1);
  cv::setRNGSeed(2026);
  auto coarse = cluster(sample, lists);
  for (int i = 0; i < lists; ++i)
    cv::normalize(coarse.row(i), coarse.row(i));
  for (int i = 0; i < sample.rows; ++i) {
    auto row = sample.row(i);
    cv::Mat scores = coarse * row.t();
    cv::Point nearest;
    cv::minMaxLoc(scores, nullptr, nullptr, nullptr, &nearest);
    row -= coarse.row(nearest.y);
  }
  static_assert(std::endian::native == std::endian::little);
  QSaveFile out(QString::fromStdString(output));
  require(out.open(QIODevice::WriteOnly), "Cannot create index");
  auto write = [&](const void *data, qint64 size) {
    require(out.write(static_cast<const char *>(data), size) == size,
            "Index write failed");
  };
  std::array<int32_t, 6> header = {sample.cols, lists, parts, 8, 0, 1};
  int64_t zero = 0;
  write("UNLPQ1\0\0", 8);
  write(header.data(), sizeof(header));
  write(&zero, 8);
  write(&zero, 8);
  write(coarse.ptr<float>(), 4LL * coarse.total());
  int width = sample.cols / parts;
  for (int s = 0; s < parts; ++s) {
    auto table =
        cluster(sample.colRange(s * width, (s + 1) * width).clone(), 256);
    write(table.ptr<float>(), 4LL * table.total());
  }
  for (int i = 0; i < lists; ++i)
    write(&zero, 8);
  require(out.commit(), "Cannot publish trained index");
  std::cout << sample.rows << " samples, " << lists << " coarse lists, "
            << parts << " subquantizers\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
