// Consumer-side case preparation and scoring. Signed fixture files are data.
#include <QCryptographicHash>
#include <QImage>
#include <QImageReader>
#include <QProcess>
#include <QSaveFile>
#include <archive.h>
#include <archive_entry.h>
#include <json/json.h>
#include "terminal_typed_expectations.h"
#include "terminal_ecl_expectations.h"
#include "terminal_boxed_expectations.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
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
  explicit SourceArchive(const J &ref,const std::set<std::string> &requested = {}) {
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
      const bool selected=std::ranges::any_of(requested,[&](const auto &member){
        return name == member || name.ends_with("/" + member);
      });
      if (!selected && (!requested.empty() || (!name.starts_with("test/") && name.find("/test/") == name.npos))) continue;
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

void verify_registrations(const J &members) {
  std::map<std::string,std::set<std::string>> requested;
  std::map<std::string,J> refs;
  for (const auto &item : members) {
    if (!item["boxed_evidence"].isObject()) continue;
    const auto &candidate=item["candidate"], &source=candidate["source"]["archive"];
    const auto &registration=item["boxed_evidence"]["registration"];
    const auto sha=source["sha256"].asString();
    const auto [entry, fresh]=refs.emplace(sha,source);
    require(fresh || entry->second==source,"Ambiguous boxed source archive identity");
    requested[sha].insert(registration["member"].asString());
    requested[sha].insert(candidate["declaration"]["independent_reference"]["abi_header"]["member"].asString());
  }
  std::map<std::string,std::unique_ptr<SourceArchive>> archives;
  for (const auto &[sha, source] : refs) archives[sha]=std::make_unique<SourceArchive>(source,requested.at(sha));
  for (const auto &item : members) {
    if (!item["boxed_evidence"].isObject()) continue;
    const auto &candidate=item["candidate"], &registration=item["boxed_evidence"]["registration"];
    const auto &archive=*archives.at(candidate["source"]["archive"]["sha256"].asString());
    const auto text=lines(archive.member(registration["member"].asString(),registration["sha256"].asString()));
    const auto line=registration["line"].asUInt();
    const auto registered="name=\"" + candidate["boxed"]["registered_name"].asString() + "\"";
    require(line>0 && line<=text.size() && text[line-1].find(registered)!=text[line-1].npos,
            "Boxed signed registration line does not name the selected function");
    const auto &abi=candidate["declaration"]["independent_reference"]["abi_header"];
    (void)archive.member(abi["member"].asString(),abi["sha256"].asString());
  }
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

J boxed_case(const fs::path &directory, const std::string &input, const J &expected, unsigned index) {
  const auto dir=directory/("case-"+std::to_string(index));
  fs::create_directory(dir);
  write(dir/"input",input);
  J result;
  result["index"]=index;
  result["input_sha256"]=hex_hash(input);
  result["refuse"]=expected.isNull();
  if (expected.isNull()) {
    result["existing_destination"]=true;
    result["reference_class"]="malformed_trailing_row";
  } else {
    write_json(dir/"expected.json",expected);
    result["expected_sha256"]=hex_hash(bytes(dir/"expected.json"));
    result["reference_class"]="independent_boxed_model";
    result["rows"]=expected["rows"].size();
    result["independent_rows"]=0;
    result["modeled_rows"]=expected["rows"].size();
  }
  return result;
}

J prepare_boxed(const J &item, const fs::path &directory, const J &policy, J plan) {
  const auto &descriptor=item["descriptor"], &evidence=item["boxed_evidence"];
  require(descriptor.isObject() && evidence.isObject(),"Missing verified boxed terminal descriptor");
  plan["boxed_evidence"]=evidence;
  const auto law=terminal_boxed::model(evidence,policy);
  if (law.empty()) {
    plan["reason"]="No independently modeled law for this admitted boxed scope";
    return plan;
  }
  const bool worksheet=evidence["operand_modes"].isArray();
  require(worksheet == (law.starts_with("database:") || law.starts_with("criteria:")),
          "Reference policy crosses literal array and worksheet modes");
  J spec;
  spec["version"]="unllm.boxed-formula-goal/1";
  for (const auto *field : {"operation","standard_sha256","standard_anchor","signature"}) spec[field]=descriptor[field];
  if (worksheet) spec["operand_modes"]=evidence["operand_modes"];
  plan["wire"]="boxed_json";
  plan["boxed_model"]=law;
  plan["finite_fixture_domain"]=worksheet;
  plan["excluded_rows"]=J(Json::arrayValue);
  J input, expected;
  input["schema"]="unllm.boxed-formula-input/1";
  expected["schema"]="unllm.boxed-formula-output/1";
  input["rows"]=expected["rows"]=J(Json::arrayValue);
  const auto add=[&](const J &row) {
    J output;
    output["id"]=row["id"];
    try {
      output["value"]=terminal_boxed::evaluate(law,row["arguments"],evidence);
    } catch (const std::exception &error) {
      J excluded;
      excluded["id"]=row["id"];
      excluded["reason"]=error.what();
      plan["excluded_rows"].append(excluded);
      return;
    }
    input["rows"].append(row);
    expected["rows"].append(output);
  };
  if (worksheet) {
    for (const auto &test : item["candidate"]["cases"]) {
      if (test["refuse"].asBool()) continue;
      const auto original=json(test["bytes"].asString());
      require(original["schema"]==input["schema"],"Sealed worksheet uses a different file wire");
      for (const auto &row : original["rows"]) add(row);
    }
  } else {
    const auto &rows=policy["fixtures"][(law=="rows" || law=="columns")?"literal_dimensions":"literal_pair"];
    for (const auto &row : rows) add(row);
    require(plan["excluded_rows"].empty(),"Independent literal fixtures cross the declared reference");
  }
  if (input["rows"].empty()) {
    plan["reason"]="No admitted worksheet rows in the independent reference domain";
    return plan;
  }
  write_json(directory/"spec.json",spec);
  write_json(directory/"input-model.json",input);
  plan["cases"].append(boxed_case(directory,bytes(directory/"input-model.json"),expected,0));
  auto invalid=input["rows"][0u];
  invalid["id"]="malformed-trailing-row";
  invalid["arguments"][0u]=json("[[0],[1,2]]");
  input["rows"].append(invalid);
  write_json(directory/"trailing-model.json",input);
  plan["cases"].append(boxed_case(directory,bytes(directory/"trailing-model.json"),J{},1));
  plan["spec_sha256"]=hex_hash(bytes(directory/"spec.json"));
  plan["state"]="ready";
  return plan;
}

J prepare(const J &item,const fs::path &directory,std::map<std::string,std::unique_ptr<SourceArchive>> &sources,
          const J &expectations, const J &boxed_policy, const J &prior) {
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
  if (!prior.isNull()) plan["historical_review"]=prior;
  if (profile["id"] == "openformula-boxed-file/1") {
    if (!prior.isNull() && !prior["eligible_after_both"].asBool()) {
      plan["reason"]="Historical semantic or independent exclusion retained";
      plan["boxed_evidence"]=item["boxed_evidence"];
      return plan;
    }
    return prepare_boxed(item,directory,boxed_policy,plan);
  }
  require(!descriptor.isNull() && profile["id"] == "standard-program-file/1",
          "No ordinary typed standard-file adapter for this profile");
  const bool image = signature["from"] == "image/gif" && signature["to"] == "image/png" &&
                     profile["wire"] == "single-frame-gif-to-png/1";
  const bool scalar = profile["from"] == "application/json";
  require(image || scalar, "No checked adapter for these file ports");
  const auto model = scalar ? terminal_typed::select(expectations,candidate,descriptor) : std::nullopt;
  const auto ecl = scalar ? terminal_ecl::select(expectations,candidate,descriptor) : std::nullopt;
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
      if (ecl) {
        const auto admitted=json(input);
        require(admitted["schema"]=="unllm.standard-arguments/1" && admitted["rows"].size()==expected["rows"].size(),
                "ECL independent model crosses the sealed input rows");
        J evaluated;
        evaluated["schema"]="unllm.standard-results/1";
        for (const auto &row : admitted["rows"]) {
          J output;
          output["id"]=row["id"];
          output["values"]=terminal_ecl::array({terminal_ecl::evaluate(*ecl,row["arguments"])});
          evaluated["rows"].append(output);
        }
        require(evaluated==expected,"Signed ECL producer results disagree with the independent ordered model");
        c["reference_class"]="independent_ecl_law_on_sealed_inputs";
        c["modeled_rows"]=evaluated["rows"].size();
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
  if (ecl) {
    const auto fresh=terminal_ecl::probes(*ecl);
    for (const bool invalid : {false,true}) {
      const auto ordinal=plan["cases"].size();
      const auto part=directory/("case-"+std::to_string(ordinal));
      fs::create_directory(part);
      write_json(part/"input",invalid ? fresh.invalid : fresh.input);
      J one;
      one["index"]=ordinal;
      one["input_sha256"]=hex_hash(bytes(part/"input"));
      one["refuse"]=invalid;
      if (invalid) {
        one["existing_destination"]=true;
        one["reference_class"]="independent_ecl_malformed_trailing_row";
      } else {
        write_json(part/"expected.json",fresh.expected);
        one["expected_sha256"]=hex_hash(bytes(part/"expected.json"));
        one["reference_class"]="independent_ecl_fresh_inputs";
        one["rows"]=one["modeled_rows"]=fresh.expected["rows"].size();
      }
      plan["cases"].append(one);
    }
  }
  require(!plan["cases"].empty(), "No authenticated cases");
  plan["spec_sha256"] = hex_hash(bytes(directory/"spec.json"));
  plan["state"] = "ready";
  return plan;
}

int prepare_all(const fs::path &inventory,const fs::path &work,const J &expectations,const J &boxed_policy) {
  const auto input = json(bytes(inventory,64 * 1024 * 1024));
  require(input["schema"] == "unllm.terminal-consumer-inventory/1" && fs::create_directory(work),
          "Expected verified terminal inventory and a fresh plan root");
  std::map<std::string,std::unique_ptr<SourceArchive>> sources;
  if (!boxed_policy.isNull()) verify_registrations(input["members"]);
  std::map<std::string,J> reviews;
  if (boxed_policy["archive_return_sha256"] == input["return_sha256"]) {
    const auto &ref=boxed_policy["archive_review"];
    const auto document=bytes(ref["path"].asString());
    require(hex_hash(document)==ref["sha256"].asString(),"Archived review differs from its policy pin");
    const auto review=json(document);
    require(review["stage"]==input["stage"] && review["rows"].size()==input["members"].size(),
            "Archived review crosses this terminal");
    for (const auto &row : review["rows"])
      require(reviews.emplace(row["logical_id"].asString(),row).second,"Repeated archived member");
  }
  for (const auto &item : input["members"]) {
    const auto id = item["binding"]["logical_id"].asString();
    require(id.size() == 64 && id.find_first_not_of("0123456789abcdef") == id.npos,"Invalid verified binding identity");
    const auto path = work/id;
    require(fs::create_directory(path), "Repeated verified binding identity");
    if (!reviews.empty()) require(reviews.contains(id),"Archived review omits a verified terminal member");
    const auto prior=reviews.empty() ? J{} : reviews.at(id);
    try {
      write_json(path/"plan.json",prepare(item,path,sources,expectations,boxed_policy,prior));
    } catch (const std::exception &error) {
      J held;
      held["binding"] = item["binding"];
      held["job"] = item["job"];
      held["family"] = item["candidate"]["family"];
      held["declared_scope"] = item["candidate"]["profile"]["scope"];
      held["state"] = "held";
      held["descriptor"] = item["descriptor"];
      if (!prior.isNull()) held["historical_review"]=prior;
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

bool compare_boxed_rows(const J &expected,const J &actual) {
  if (!actual.isObject() || actual.size()!=2 || expected["schema"]!=actual["schema"] ||
      !actual["rows"].isArray() || actual["rows"].size()!=expected["rows"].size()) return false;
  for (Json::ArrayIndex i=0;i<expected["rows"].size();++i) {
    const auto &a=expected["rows"][i], &b=actual["rows"][i];
    if (!b.isObject() || b.size()!=2 || a["id"]!=b["id"] || !b.isMember("value")) return false;
    const auto &x=a["value"], &y=b["value"];
    if (x.isNumeric() && y.isNumeric()) {
      const auto left=x.asDouble(), right=y.asDouble();
      if (!std::isfinite(right) || std::abs(left-right)>1e-12*std::max({1.,std::abs(left),std::abs(right)})) return false;
    } else if (x!=y) return false;
  }
  return true;
}

J preview_worksheets(const J &preflight,const J &policy) {
  require(preflight["schema"]=="unllm.corpus-mining-preflight/1" &&
              preflight["jobs"].isObject() && preflight["jobs"].size()<=2500,
          "Expected bounded prospective source observations");
  J report, rows(Json::arrayValue);
  report["schema"]="unllm.worksheet-independent-model-preview/1";
  report["candidate_executions"]=0;
  report["verified_bindings"]=0;
  for (const auto &candidate : preflight["jobs"]) {
    const auto &boxed=candidate["boxed"], &reference=candidate["declaration"]["independent_reference"];
    if (!boxed["operand_modes"].isArray()) continue;
    J envelope;
    envelope["standard"]=reference["standard"];
    envelope["operand_modes"]=boxed["operand_modes"];
    envelope["parameter_roles"]=reference["typed_role_witness"]["parameter_roles"];
    const auto law=terminal_boxed::model(envelope,policy);
    if (law.empty()) continue;
    J entry;
    entry["operation"]=boxed["operation"];
    entry["reference_kind"]="model_compared_to_sealed_prospective_reference";
    entry["observations"]=J(Json::arrayValue);
    for (const auto &observed : reference["cases"]) {
      J row;
      row["id"]=observed["id"];
      try {
        auto computed=terminal_boxed::evaluate(law,observed["arguments"],envelope);
        const auto &reference_value=observed["expected"];
        row["modeled"]=computed;
        row["supplied_reference"]=reference_value;
        row["matches"]=computed.isNumeric() && reference_value.isNumeric()
          ? std::abs(computed.asDouble()-reference_value.asDouble())<=
            1e-12*std::max({1.,std::abs(computed.asDouble()),std::abs(reference_value.asDouble())})
          : computed==reference_value;
      } catch (const std::exception &error) {
        row["held"]=error.what();
      }
      entry["observations"].append(row);
    }
    rows.append(entry);
  }
  report["rows"]=rows;
  return report;
}
using Tables = std::map<unsigned,J>;

struct CompositionSearch {
  std::array<Tables,3> by_calls;
  unsigned visited{};
};

CompositionSearch bit_composition_search() {
  CompositionSearch search;
  search.by_calls[0].emplace(12,"left");
  search.by_calls[0].emplace(10,"right");
  for (std::size_t calls=1; calls<search.by_calls.size(); ++calls) {
    auto &next=search.by_calls[calls];
    for (const auto &[table,subtree] : search.by_calls[calls-1]) {
      J node;
      node["operation"]="subtract";
      node["arguments"]=terminal_ecl::array({-1,subtree});
      next.try_emplace(15^table,node);
      ++search.visited;
    }
    for (std::size_t left=0; left<calls; ++left) {
      for (const auto &[a,left_tree] : search.by_calls[left]) {
        for (const auto &[b,right_tree] : search.by_calls[calls-1-left]) {
          for (const bool conjunction : {true,false}) {
            J node;
            node["operation"]=conjunction ? "and" : "or";
            node["arguments"]=terminal_ecl::array({left_tree,right_tree});
            next.try_emplace(conjunction ? (a&b) : (a|b),node);
            ++search.visited;
          }
        }
      }
    }
  }
  return search;
}

void save_ecl_probe(const fs::path &directory,const terminal_ecl::Law &law) {
  require(fs::create_directory(directory),"Expected a fresh ECL comparison directory");
  const auto fresh=terminal_ecl::probes(law);
  write_json(directory/"input.json",fresh.input);
  write_json(directory/"expected.json",fresh.expected);
  write_json(directory/"invalid.json",fresh.invalid);
}

void prepare_ecl_deck(const J &policy,const J &input,const fs::path &work) {
  require(input["schema"]=="unllm.corpus-mining-preflight/1" && input["candidate_attempts"]==0 &&
              input["jobs"].isObject() && fs::create_directory(work),
          "Expected a candidate-free deck and a new comparison directory");
  const auto search=bit_composition_search();
  J index;
  std::set<std::string> projections,bits;
  J rows(Json::arrayValue);
  for (const auto &id : input["jobs"].getMemberNames()) {
    require(id.size()==36 && id.starts_with("family-bulk-") &&
              id.find_first_not_of("0123456789abcdef",12)==id.npos,"Malformed candidate ID in ECL deck");
    const auto &candidate=input["jobs"][id];
    const auto &desc=candidate["standard_program"];
    const auto law=terminal_ecl::select(policy,candidate,desc);
    require(law.has_value() && law->kind!=terminal_ecl::Kind::integer_predicate,"Unexpected profile in the ECL deck");
    auto directory=work/id;
    save_ecl_probe(directory,*law);
    J row;
    row["id"]=id;
    row["operation"]=desc["operation"];
    row["signature"]=desc["signature"];
    row["fresh_rows"]=terminal_ecl::probes(*law).expected["rows"].size();
    row["sealed_reference_rows_agree"]=0;
    for (const auto &test : candidate["cases"]) {
      if (test["refuse"].asBool()) continue;
      const auto inputs=json(test["bytes"].asString());
      require(inputs["schema"]=="unllm.standard-arguments/1" && test["expected"]["schema"]=="unllm.standard-results/1" &&
                  inputs["rows"].size()==test["expected"]["rows"].size(),"Malformed sealed ECL evidence");
      for (Json::ArrayIndex i=0; i<inputs["rows"].size(); ++i) {
        const auto &before=inputs["rows"][i], &after=test["expected"]["rows"][i];
        require(before["id"]==after["id"] && after["values"]==terminal_ecl::array({terminal_ecl::evaluate(*law,before["arguments"])}),
                "Producer example differs from independent ECL model");
        row["sealed_reference_rows_agree"]=row["sealed_reference_rows_agree"].asUInt()+1;
      }
    }
    if (law->kind==terminal_ecl::Kind::projection) {
      row["family"]="cons_projection";
      row["path_in_evaluation_order"]=law->path;
      row["within_roster_composition_only"]=law->path.size()>1;
      row["composition_precondition"]="Input is NIL or pair. At each later step NIL is accepted and a non-NIL atom is outside the path domain.";
      projections.insert(hex_hash(bytes(directory/"expected.json")));
    } else {
      row["family"]="fixed_integer_boolean";
      row["truth_table"]=law->table;
      row["semantic_search_bound"]=2;
      row["candidate_expressions_visited"]=search.visited;
      for (std::size_t i=0; i<search.by_calls.size(); ++i) {
        if (const auto position=search.by_calls[i].find(law->table); position!=search.by_calls[i].end()) {
          row["expression"]=position->second;
          row["primitive_calls"]=static_cast<unsigned>(i);
          break;
        }
      }
      require(row["expression"].isObject(),"No bounded expression for the requested truth table");
      write_json(directory/"expression.json",row["expression"]);
      bits.insert(hex_hash(bytes(directory/"expected.json")));
    }
    rows.append(row);
  }
  index["schema"]="unllm.ecl-comparison-reference/1";
  index["rows"]=rows;
  index["distinguishable_projection_vectors"]=static_cast<unsigned>(projections.size());
  index["distinguishable_bit_vectors"]=static_cast<unsigned>(bits.size());
  index["prospective_base_primitives"]=terminal_ecl::array({"a","d"});
  index["candidate_runtime_launches"]=0;
  write_json(work/"index.json",index);
}

struct ParentAssay {
  const J &parts;
  const J &rows;
  fs::path scratch;
  unsigned invocations{};
  using Column=std::vector<int>;

  Column expression(const J &value,unsigned depth=0) {
    require(depth<=2,"Parent expression exceeds the bounded search");
    if (value.isInt()) {
      require(value.asInt()==-1,"Unexpected complement literal");
      return Column(rows.size(),-1);
    }
    if (value=="left" || value=="right") {
      Column result;
      const auto position=value=="left" ? 0u : 1u;
      for (const auto &row : rows) result.push_back(row["arguments"][position].asInt());
      return result;
    }
    require(value.isObject() && value.size()==2 && value["arguments"].isArray() && value["arguments"].size()==2,
            "Invalid typed parent expression");
    const auto operation=value["operation"].asString();
    require(operation=="and" || operation=="or" || operation=="subtract","Unexpected parent operation");
    const auto left=expression(value["arguments"][0u],depth+1);
    const auto right=expression(value["arguments"][1u],depth+1);
    const auto &verified=parts[operation];
    const fs::path program=verified["path"].asString();
    require(program.is_absolute() && fs::canonical(program)==program &&
                hex_hash(bytes(program,64*1024*1024))==verified["sha256"].asString(),"Crossed parent executable pin");
    const auto &files=verified["runtime"]["runtime"]["files"];
    require(files.isObject() && !files.empty(),"Parent executable runtime closure is missing");
    for (const auto &name : files.getMemberNames()) {
      const fs::path runtime=program.parent_path()/"runtime"/name;
      require(fs::path(name).filename()==name && fs::canonical(runtime)==runtime &&
              hex_hash(bytes(runtime,64*1024*1024))==files[name].asString(),"Crossed parent runtime pin");
    }
    require(invocations<2,"More native calls than the bounded parent plan");
    const auto dir=scratch/("step-"+std::to_string(invocations++));
    require(fs::create_directory(dir),"Parent comparison step already exists");
    J input;
    input["schema"]="unllm.standard-arguments/1";
    for (Json::ArrayIndex i=0;i<rows.size();++i) {
      require(left[i]>=-32768 && left[i]<=32767 && right[i]>=-32768 && right[i]<=32767,
              "Signed intermediate cannot be converted losslessly to the typed branch");
      J row;
      row["id"]=rows[i]["id"];
      row["arguments"]=terminal_ecl::array({left[i],right[i]});
      input["rows"].append(row);
    }
    const auto infile=dir/"input.json", outfile=dir/"actual.json";
    write_json(infile,input);
    QProcess proc;
    proc.setWorkingDirectory(QString::fromStdString(dir.string()));
    proc.setStandardOutputFile(QString::fromStdString((dir/"stdout").string()));
    proc.setStandardErrorFile(QString::fromStdString((dir/"stderr").string()));
    proc.start(QString::fromStdString(program.string()),{QString::fromStdString(infile.string()),QString::fromStdString(outfile.string())});
    if (!proc.waitForFinished(15000)) {
      proc.kill();
      proc.waitForFinished();
      throw std::runtime_error("Ordinary parent step did not finish");
    }
    require(proc.exitStatus()==QProcess::NormalExit && proc.exitCode()==0,"Ordinary parent step refused");
    const auto result=json(bytes(outfile));
    require(result["schema"]=="unllm.standard-results/1" && result["rows"].size()==rows.size(),"Parent step crossed output envelope");
    Column actual;
    for (Json::ArrayIndex i=0;i<rows.size();++i) {
      const auto &row=result["rows"][i];
      require(row["id"]==rows[i]["id"] && row["values"].isArray() && row["values"].size()==1 &&
              row["values"][0u].isInt(),"Parent step crossed ordered integer output");
      actual.push_back(row["values"][0u].asInt());
    }
    J trace;
    trace["operation"]=operation;
    trace["program"]=verified;
    trace["stdout_sha256"]=hex_hash(bytes(dir/"stdout"));
    trace["output_sha256"]=hex_hash(bytes(outfile));
    write_json(dir/"verified-use.json",trace);
    return actual;
  }
};

void run_parent_assay(const J &policy,const J &parts,const J &expression,const fs::path &input_path,
                      const fs::path &output,const fs::path &scratch) {
  const auto input=json(bytes(input_path,65536));
  const auto &rows=input["rows"];
  require(policy["ecl"]["schema"]=="unllm.terminal-ecl-expectations/1" && input.isObject() &&
              input.size()==2 && input["schema"]=="unllm.standard-arguments/1" && rows.isArray() &&
              rows.size()>0 && rows.size()<=64,"Invalid parent assay envelope");
  const auto status=fs::symlink_status(output);
  require(!fs::exists(status) || (fs::is_regular_file(status) && !fs::equivalent(input_path,output)),
          "Invalid parent assay destination");
  std::set<std::string> ids;
  for (const auto &row : rows) {
    const auto &args=row["arguments"];
    require(row.isObject() && row.size()==2 && row["id"].isString() && !row["id"].asString().empty() &&
                row["id"].asString().size()<=96 && row["id"].asString().find('\0')==std::string::npos &&
                ids.insert(row["id"].asString()).second && args.isArray() && args.size()==2,
            "Invalid ordered parent assay row");
    for (const auto &arg : args)
      require((arg.type()==Json::intValue || arg.type()==Json::uintValue) && arg.isInt() && arg.asInt()>=-4096 && arg.asInt()<=4096,"Parent assay input crossed bounded signed integers");
  }
  require(fs::create_directory(scratch),"Use fresh scratch for a parent expression");
  ParentAssay assay{parts,rows,scratch};
  const auto values=assay.expression(expression);
  J result;
  result["schema"]="unllm.standard-results/1";
  for (Json::ArrayIndex i=0;i<rows.size();++i) {
    J row;
    row["id"]=rows[i]["id"];
    row["values"]=terminal_ecl::array({values[i]});
    result["rows"].append(row);
  }
  QSaveFile file(QString::fromStdString(output.string()));
  file.setDirectWriteFallback(false);
  Json::StreamWriterBuilder writer;
  const auto data=QByteArray::fromStdString(Json::writeString(writer,result));
  require(file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.commit(),
          "Failed to publish the composed parent result atomically");
}

} // namespace

int main(int argc,char **argv) {
  try {
    if (argc==5 && std::string_view(argv[1])=="ecl-deck") {
      prepare_ecl_deck(json(bytes(argv[2])),json(bytes(argv[3],64*1024*1024)),argv[4]);
      return 0;
    }
    if (argc==5 && std::string_view(argv[1])=="ecl-control") {
      J candidate;
      candidate["family"]="ecl";
      const auto law=terminal_ecl::select(json(bytes(argv[2])),candidate,json(bytes(argv[3])));
      require(law.has_value() && law->kind==terminal_ecl::Kind::integer_predicate,"Expected the qualified INTEGERP control descriptor");
      save_ecl_probe(argv[4],*law);
      return 0;
    }
    if (argc==8 && std::string_view(argv[1])=="ecl-compose") {
      run_parent_assay(json(bytes(argv[2])),json(bytes(argv[3])),json(bytes(argv[4])),argv[5],argv[6],argv[7]);
      return 0;
    }
    if (argc==5 && std::string_view(argv[1])=="preview-worksheet") {
      require(!fs::exists(argv[4]),"Worksheet preview needs a fresh receipt");
      write_json(argv[4],preview_worksheets(json(bytes(argv[2],64*1024*1024)),json(bytes(argv[3]))));
      return 0;
    }
    if (argc >= 4 && argc <= 6 && std::string_view(argv[1]) == "prepare")
      return prepare_all(argv[2],argv[3],argc >= 5 && std::string_view(argv[4])!="-" ? json(bytes(argv[4])) : J{},
                         argc == 6 ? json(bytes(argv[5])) : J{});
    require(argc == 6 && std::string_view(argv[1]) == "score","Usage: terminal-reference prepare INVENTORY NEW_PLAN [TYPED_POLICY] | score WIRE EXPECTED ACTUAL RECEIPT");
    J score;
    if (std::string_view(argv[2]) == "visible_rgba") score = compare_images(argv[3],argv[4]);
    else {
      const std::string_view wire = argv[2];
      require(wire == "ordered_json" || wire == "ordered_float_json" || wire == "boxed_json", "Unknown scoring wire");
      const auto expected = json(bytes(argv[3])), actual = json(bytes(argv[4]));
      score["rows"] = expected["rows"].size();
      score["passed"] = wire == "ordered_float_json" ? compare_floating_rows(expected,actual) :
                        wire == "boxed_json" ? compare_boxed_rows(expected,actual) : expected == actual;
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
