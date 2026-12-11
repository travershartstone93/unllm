// Consumer-side case preparation and scoring. Signed fixture files are data.
#include <QCryptographicHash>
#include <QImage>
#include <QImageReader>
#include <archive.h>
#include <archive_entry.h>
#include <json/json.h>
#include "terminal_typed_expectations.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <vector>
#include <sstream>
#include <stdexcept>

namespace {
using J = Json::Value;
namespace fs = std::filesystem;
constexpr auto max_fixture_bytes = 4 * 1024 * 1024;
constexpr auto max_archive_bytes = 128 * 1024 * 1024;

void require(bool condition, const std::string &reason) {
  if (!condition) throw std::runtime_error(reason);
}

std::string hex_hash(std::string_view bytes) {
  return QCryptographicHash::hash(QByteArrayView(bytes.data(), bytes.size()), QCryptographicHash::Sha256)
      .toHex().toStdString();
}

std::string bytes(const fs::path &path, std::uintmax_t max = max_fixture_bytes) {
  require(fs::is_regular_file(path) && fs::file_size(path) <= max, "Unavailable or oversized file " + path.string());
  std::ifstream in(path, std::ios::binary);
  require(bool(in), "Unable to read " + path.string());
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

J json(std::string_view bytes) {
  Json::CharReaderBuilder reader;
  Json::CharReaderBuilder::strictMode(&reader.settings_);
  reader["rejectDupKeys"] = true;
  reader["failIfExtra"] = true;
  std::unique_ptr<Json::CharReader> parser(reader.newCharReader());
  J result;
  std::string error;
  require(parser->parse(bytes.data(), bytes.data() + bytes.size(), &result, &error), "Invalid JSON " + error);
  return result;
}

void write(const fs::path &file, std::string_view contents) {
  std::ofstream out(file,std::ios::binary);
  out.write(contents.data(), contents.size());
  require(bool(out), "Unable to write " + file.string());
}

void write_json(const fs::path &file,const J &value) {
  Json::StreamWriterBuilder writer;
  writer["indentation"] = "";
  write(file, Json::writeString(writer,value) + "\n");
}

std::string unhex(const std::string &hex) {
  require(hex.size() % 2 == 0 && hex.size() <= 2 * max_fixture_bytes &&
              hex.find_first_not_of("0123456789abcdef") == hex.npos, "Invalid bounded hexadecimal input");
  return QByteArray::fromHex(QByteArray::fromStdString(hex)).toStdString();
}

class SourceArchive {
  std::map<std::string,std::string> files;
public:
  explicit SourceArchive(const J &ref) {
    const fs::path path = ref["path"].asString();
    const auto packed = bytes(path,max_archive_bytes);
    require(path.is_absolute() && hex_hash(packed) == ref["sha256"].asString(), "Signed source archive pin differs");
    const std::unique_ptr<archive, decltype(&archive_read_free)> stream(archive_read_new(),archive_read_free);
    archive_read_support_filter_all(stream.get());
    archive_read_support_format_tar(stream.get());
    require(archive_read_open_memory(stream.get(),packed.data(),packed.size()) == ARCHIVE_OK, "Cannot open signed source");
    archive_entry *entry = nullptr;
    std::uintmax_t total = 0;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(stream.get(),&entry)) == ARCHIVE_OK) {
      if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_hardlink(entry)) continue;
      const std::string name = archive_entry_pathname(entry);
      if (!name.starts_with("test/") && name.find("/test/") == name.npos) continue;
      const fs::path relative(name);
      const auto size = archive_entry_size(entry);
      require(relative.is_relative() && relative.lexically_normal() == relative && *relative.begin() != ".." &&
              size >= 0 && size <= max_fixture_bytes && (total += size) <= max_archive_bytes,
              "Signed fixture archive exceeds consumer bounds");
      std::string content(size,'\0');
      std::size_t offset = 0;
      while (offset < content.size()) {
        const auto count = archive_read_data(stream.get(), content.data() + offset, content.size() - offset);
        require(count > 0, "Truncated signed fixture file");
        offset += count;
      }
      require(files.emplace(name,std::move(content)).second, "Repeated signed fixture archive member");
    }
    require(status == ARCHIVE_EOF, "Signed fixture archive read failed");
  }

  const std::string &member(const std::string &relative,const std::string &pin) const {
    const std::string *result = nullptr;
    for (const auto &[path,content] : files) {
      if (path != relative && !path.ends_with("/" + relative)) continue;
      require(result == nullptr, "Ambiguous signed fixture path");
      result = &content;
    }
    require(result && hex_hash(*result) == pin, "Crossed signed fixture member " + relative);
    return *result;
  }

  const std::string &image_pair(const std::string &input,const std::string &expected_pin) const {
    const std::string *result = nullptr;
    for (const auto &[path,content] : files) {
      if (!path.ends_with(".gif") || content != input) continue;
      const auto reference = files.find(path.substr(0,path.size()-4) + ".png-check");
      if (reference == files.end() || hex_hash(reference->second) != expected_pin) continue;
      require(!result, "Ambiguous signed image fixture pair");
      result = &reference->second;
    }
    require(result, "No exact signed reference for this image input");
    return *result;
  }
};

J boxed_arguments(const J &args) {
  J result(Json::arrayValue);
  for (const auto &value : args) {
    if (value.isObject() && value.isMember("miller_field")) {
      J v;
      v["vector"].append("miller_field");
      v["vector"].append(value["miller_field"]);
      result.append(v);
    } else if (value.isObject() && value.isMember("bytes_hex")) {
      std::string bits;
      for (unsigned char byte : unhex(value["bytes_hex"].asString()))
        for (int i = 7; i >= 0; --i) bits += byte & (1 << i) ? '1' : '0';
      J v;
      v["bits"] = bits;
      result.append(v);
    } else {
      result.append(value);
    }
  }
  return result;
}

std::vector<std::string> lines(const std::string &file) {
  std::istringstream in(file);
  std::vector<std::string> result;
  for (std::string line; std::getline(in,line);) result.push_back(line);
  return result;
}

std::optional<std::string> fixture_value(const J &origin, const std::string &expected_file) {
  const auto row = lines(expected_file);
  if (origin.isMember("expected_line")) {
    const unsigned number = origin["expected_line"].asUInt();
    if (number == 0 || number > row.size()) return std::nullopt;
    try {
      // The signed fixture encodes individual text outputs as JSON strings.
      const auto text = json("[" + row[number-1] + "]");
      if (text.size() == 1 && text[0].isString()) return text[0].asString();
    } catch (const std::exception &) {}
  }
  if (origin["format"] != "preserved_record_assignment") return std::nullopt;
  const unsigned number = origin["input_record"].asUInt();
  if (number == 0 || number > row.size()) return std::nullopt;
  if (row[0].find('=') != row[0].npos) {
    const auto &line = row[number - 1];
    const auto field = line.find_last_of(',');
    const auto equals = line.find('=', field == line.npos ? 0 : field+1);
    if (equals != line.npos) return line.substr(equals+1);
  } else {
    const auto column = row[0].find_last_of(' ');
    if (number < row.size() && column != row[0].npos && column+1 <= row[number].size()) {
      auto value = row[number].substr(column+1);
      if (const auto stop = value.find_last_not_of(' '); stop != value.npos) return value.substr(0,stop+1);
      return std::string{};
    }
  }
  return std::nullopt;
}

unsigned signed_rows(const J &input,const J &expected,const J &claim,const SourceArchive &source) {
  unsigned independent = 0;
  require(input["rows"].size() == expected["rows"].size(), "Signed case row count differs");
  for (Json::ArrayIndex i = 0; i < input["rows"].size(); ++i) {
    const auto &in = input["rows"][i], &out = expected["rows"][i];
    require(in["id"] == out["id"] && out["values"].size() == 1, "Signed case row order or arity differs");
    bool joined = false, literal = false;
    for (const auto &witness : claim["signed_oracles"]) {
      if (boxed_arguments(witness["arguments"]) != in["arguments"] || witness["expected"] != out["values"][0]) continue;
      const auto &origin = witness["origin"];
      for (const auto *key : {"command","input","program"}) {
        if (origin.isMember(key)) source.member(origin[key].asString(),origin[std::string(key)+"_sha256"].asString());
      }
      const auto &expectation = source.member(origin["expected"].asString(),origin["expected_sha256"].asString());
      const auto got = fixture_value(origin,expectation);
      literal = literal || (got && J(*got) == witness["expected"]);
      joined = true;
    }
    require(joined, "A checked vector does not join any signed source observation");
    independent += literal;
  }
  return independent;
}

J prepare(const J &item,const fs::path &directory,std::map<std::string,std::unique_ptr<SourceArchive>> &sources,
          const J &expectations) {
  const auto &candidate = item["candidate"], &descriptor = item["descriptor"], &signature = descriptor["signature"];
  const auto &source = candidate["source"]["archive"], &claim = candidate["source_claim"];
  const auto &profile = candidate["profile"];
  J plan;
  plan["job"] = item["job"];
  plan["binding"] = item["binding"];
  plan["descriptor"] = descriptor;
  plan["family"] = candidate["family"];
  plan["declared_scope"] = profile["scope"];
  plan["producer_evidence"] = item["producer_tested"];
  plan["qualification_manifest"] = item["qualification_manifest"];
  plan["terminal_checkpoint"] = item["checkpoint_sha256"];
  plan["cases"] = J(Json::arrayValue);
  plan["state"] = "held";
  require(!descriptor.isNull() && profile["id"] == "standard-program-file/1",
          "No ordinary typed standard-file adapter for this profile");
  const bool image = signature["from"] == "image/gif" && signature["to"] == "image/png" &&
                     profile["wire"] == "single-frame-gif-to-png/1";
  const bool scalar = profile["from"] == "application/json";
  require(image || scalar, "No checked adapter for these file ports");
  const auto model = scalar ? terminal_typed::select(expectations,candidate,descriptor) : std::nullopt;
  J spec;
  spec["signature"] = signature;
  if (image) {
    spec["version"] = "unllm.standard-file-conversion/1";
    spec["wire"] = profile["wire"];
    plan["wire"] = "visible_rgba";
    plan["finite_fixture_domain"] = false;
  } else {
    spec["version"] = "unllm.standard-program-goal/1";
    spec["operation"] = descriptor["operation"];
    spec["standard_sha256"] = descriptor["standard_sha256"];
    plan["wire"] = "ordered_json";
    plan["finite_fixture_domain"] = claim["allowed_arguments"].isArray();
  }
  plan["source_archive"] = source;
  if (image || claim["signed_oracles"].isArray()) {
    const auto sha = source["sha256"].asString();
    if (!sources.contains(sha)) sources[sha] = std::make_unique<SourceArchive>(source);
  }
  write_json(directory/"spec.json",spec);
  for (const auto &test : candidate["cases"]) {
    const auto ordinal = plan["cases"].size();
    const bool refuses = test["refuse"].asBool();
    const auto dir = directory / ("case-" + std::to_string(ordinal));
    fs::create_directory(dir);
    const auto input = image ? unhex(test["bytes_hex"].asString()) : test["bytes"].asString();
    require(!input.empty(), "Terminal supplies no transport input bytes");
    write(dir/"input",input);
    J c;
    c["index"] = ordinal;
    c["input_sha256"] = hex_hash(input);
    c["refuse"] = refuses;
    if (refuses) {
      c["existing_destination"] = test["existing_destination"];
      c["reference_class"] = "sealed_refusal_contract";
    } else if (image) {
      const auto &archive = *sources.at(source["sha256"].asString());
      const auto &witness = test["source_witness"];
      archive.member(witness["member"].asString(),witness["sha256"].asString());
      const auto &reference = archive.image_pair(input,test["signed_png_sha256"].asString());
      write(dir/"expected.png",reference);
      c["expected_sha256"] = hex_hash(reference);
      c["reference_class"] = "independent_pixels_from_signed_fixture";
      c["rows"] = 1;
      c["independent_rows"] = 1;
    } else {
      const auto &expected = test["expected"];
      require(expected["schema"] == "unllm.standard-results/1" && expected["rows"].isArray(),
              "No declared ordered output fixture");
      write_json(dir/"expected.json",expected);
      c["expected_sha256"] = hex_hash(bytes(dir/"expected.json"));
      c["rows"] = expected["rows"].size();
      c["reference_class"] = "sealed_provider_expectation";
      c["independent_rows"] = 0;
      if (claim["signed_oracles"].isArray()) {
        c["independent_rows"] = signed_rows(json(input),expected,claim,*sources.at(source["sha256"].asString()));
        c["reference_class"] = "signed_upstream_fixture_readback";
      }
      if (model) {
        const auto given = json(input);
        require(given["schema"] == "unllm.standard-arguments/1" && given["rows"].size() == expected["rows"].size(),
                "Modeled cases do not join the sealed input extent");
        J computed;
        computed["schema"] = "unllm.standard-results/1";
        computed["rows"] = J(Json::arrayValue);
        for (Json::ArrayIndex i = 0; i < given["rows"].size(); ++i) {
          const auto &original = given["rows"][i];
          require(original["id"] == expected["rows"][i]["id"], "Modeled case crosses the sealed row order");
          J row;
          row["id"] = original["id"];
          row["values"].append(terminal_typed::evaluate(*model,original["arguments"],expectations));
          computed["rows"].append(row);
        }
        c["producer_expected_sha256"] = c["expected_sha256"];
        fs::rename(dir/"expected.json",dir/"producer-expected.json");
        write_json(dir/"expected.json",computed);
        c["expected_sha256"] = hex_hash(bytes(dir/"expected.json"));
        c["reference_class"] = "independent_typed_law_on_sealed_inputs";
        c["modeled_rows"] = computed["rows"].size();
        if (*model == terminal_typed::Law::segment_distance) c["score_wire"] = "ordered_float_json";
      }
    }
    plan["cases"].append(c);
  }
  require(!plan["cases"].empty(), "No authenticated cases");
  plan["spec_sha256"] = hex_hash(bytes(directory/"spec.json"));
  plan["state"] = "ready";
  return plan;
}

int prepare_all(const fs::path &inventory,const fs::path &work,const J &expectations) {
  const auto input = json(bytes(inventory,64 * 1024 * 1024));
  require(input["schema"] == "unllm.terminal-consumer-inventory/1" && fs::create_directory(work),
          "Expected verified terminal inventory and a fresh plan root");
  std::map<std::string,std::unique_ptr<SourceArchive>> sources;
  for (const auto &item : input["members"]) {
    const auto id = item["binding"]["logical_id"].asString();
    require(id.size() == 64 && id.find_first_not_of("0123456789abcdef") == id.npos,"Invalid verified binding identity");
    const auto path = work/id;
    require(fs::create_directory(path), "Repeated verified binding identity");
    try {
      write_json(path/"plan.json",prepare(item,path,sources,expectations));
    } catch (const std::exception &error) {
      J held;
      held["binding"] = item["binding"];
      held["job"] = item["job"];
      held["family"] = item["candidate"]["family"];
      held["declared_scope"] = item["candidate"]["profile"]["scope"];
      held["state"] = "held";
      held["reason"] = error.what();
      write_json(path/"plan.json",held);
    }
  }
  return 0;
}

QImage read_png(const std::string &path) {
  require(fs::is_regular_file(path) && fs::file_size(path) <= max_fixture_bytes,"PNG exceeds file bound");
  QImageReader reader(QString::fromStdString(path),"png");
  const auto size = reader.size();
  require(size.isValid() && size.width() <= 1024 && size.height() <= 1024, "PNG exceeds frame bounds");
  auto image = reader.read().convertToFormat(QImage::Format_RGBA8888);
  require(!image.isNull(), "Invalid PNG output");
  return image;
}

J compare_images(const std::string &reference,const std::string &actual) {
  const auto a = read_png(reference), b = read_png(actual);
  J score;
  score["dimensions_match"] = a.size() == b.size();
  unsigned mismatches = 0;
  if (a.size() == b.size()) {
    for (int y = 0; y < a.height(); ++y) {
      const auto *p = a.constScanLine(y), *q = b.constScanLine(y);
      for (int x = 0; x < a.width(); ++x, p += 4, q += 4)
        mismatches += p[3] != q[3] || (p[3] && !std::equal(p,p+3,q));
    }
  }
  score["pixels_compared"] = a.size() == b.size() ? a.width()*a.height() : 0;
  score["visible_rgba_match"] = a.size() == b.size() && mismatches == 0;
  score["signed_png_bytes_equal"] = bytes(reference) == bytes(actual);
  score["passed"] = score["visible_rgba_match"];
  return score;
}

bool compare_floating_rows(const J &expected, const J &actual) {
  if (!actual.isObject() || actual.size() != 2 || expected["schema"] != actual["schema"] ||
      !actual["rows"].isArray() || expected["rows"].size() != actual["rows"].size()) return false;
  for (Json::ArrayIndex i = 0; i < expected["rows"].size(); ++i) {
    const auto &a = expected["rows"][i], &b = actual["rows"][i];
    if (!b.isObject() || b.size() != 2 || a["id"] != b["id"] || !b["values"].isArray() ||
        b["values"].size() != 1 || b["values"][0u].type() != Json::realValue) return false;
    const auto x = a["values"][0u].asDouble(), y = b["values"][0u].asDouble();
    if (!std::isfinite(y) || std::abs(x - y) > 1e-12 * std::max(1.0, std::abs(x))) return false;
  }
  return true;
}
} // namespace

int main(int argc,char **argv) {
  try {
    if ((argc == 4 || argc == 5) && std::string_view(argv[1]) == "prepare")
      return prepare_all(argv[2],argv[3],argc == 5 ? json(bytes(argv[4])) : J{});
    require(argc == 6 && std::string_view(argv[1]) == "score","Usage: terminal-reference prepare INVENTORY NEW_PLAN [TYPED_POLICY] | score WIRE EXPECTED ACTUAL RECEIPT");
    J score;
    if (std::string_view(argv[2]) == "visible_rgba") score = compare_images(argv[3],argv[4]);
    else {
      const std::string_view wire = argv[2];
      require(wire == "ordered_json" || wire == "ordered_float_json", "Unknown scoring wire");
      const auto expected = json(bytes(argv[3])), actual = json(bytes(argv[4]));
      score["rows"] = expected["rows"].size();
      score["passed"] = wire == "ordered_float_json" ? compare_floating_rows(expected,actual) : expected == actual;
    }
    score["reference_sha256"] = hex_hash(bytes(argv[3]));
    score["output_sha256"] = hex_hash(bytes(argv[4]));
    write_json(argv[5],score);
    return score["passed"].asBool() ? 0 : 1;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
}
