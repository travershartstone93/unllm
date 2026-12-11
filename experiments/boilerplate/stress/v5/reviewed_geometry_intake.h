#pragma once

#include "reviewed_row_file_intake.h"
#include "unllm/catalog_search_choice.h"

namespace v5 {
inline RecordIntake ground_rectangular_measure(const std::string &request, const std::string &answer) {
  using binding_admission::object;
  const auto str = Json::string;
  RecordIntake intake;
  RowFileReview review(intake);
  if (request.size() > unllm::row_file::request_limit) {
    review.ask("request","Review the row-file requirements in at most 8192 bytes.");
    return intake;
  }
  constexpr auto icase = std::regex_constants::icase;
  static const std::regex purpose(
      R"((?:build|create|write|make) (?:a|an) (?:file |command-line )?(?:tool|utility|program) for (?:a |an |the )?(?:[a-z]+ ){0,2}[a-z]+)", icase);
  static const std::regex dimensions(
      R"(each (?:input )?(?:row|record) (?:has|contains|supplies) (?:an id|an identifier) and (?:the )?(?:outside )?(length, width,? and height|length and width) of (?:a |the )?(closed rectangular (?:box|prism)|rectangle),? in whole centim(?:etres|eters) from ([0-9]{1,7}) (?:through|to) ([0-9]{1,7})(?: inclusive)?)", icase);
  static const std::regex result(
      R"((?:return|report|write) (?:the )?(total area of all six faces|area|volume) in (square|cubic) centim(?:etres|eters) for each (?:id|identifier),? keeping (?:the )?(?:input|original) order)", icase);
  static const std::regex failure(
      R"((?:(?:leave|keep) (?:the )?(?:existing|prior) (?:output|destination) file (?:untouched|unchanged) if (?:any|a) row is (?:malformed|invalid)(?: or a dimension is out of range)?|if (?:any|a) row is (?:malformed|invalid)(?: or a dimension is out of range)?,? (?:leave|keep) (?:the )?(?:existing|prior) (?:output|destination) file (?:untouched|unchanged)))", icase);
  for (const auto &clause : record_source_clauses(request)) {
    review.cite(clause);
    auto text = clause.statement;
    std::ranges::transform(text,text.begin(),[](unsigned char ch){return static_cast<char>(std::tolower(ch));});
    std::smatch match;
    const auto claim = [&](const std::string &key, const Json &fact) { review.claim(key,fact,clause.id); };
    if (text.size() <= 512 && std::regex_match(text,match,dimensions)) {
      auto roles = Json::array();
      roles.push(str("length")); roles.push(str("width"));
      if (match[1].str().find("height") != std::string::npos) roles.push(str("height"));
      const auto lo = std::stoll(match[3].str()), hi = std::stoll(match[4].str());
      if (lo < 1 || hi < lo || hi > unllm::standard_program::sql::postgres_magnitude ||
          (roles.size()==2) != (match[2].str()=="rectangle")) {
        review.ask("input.dimensions","Match a rectangular shape to ordered, positive whole-centimetre dimensions.");
      } else {
        claim("input.roles",roles);
        claim("input.identity",str("row_id"));
        claim("input.unit",str("centimetre"));
        claim("input.range",object({{"minimum",Json::number(lo)},{"maximum",Json::number(hi)}}));
      }
    } else if (text.size() <= 512 && std::regex_match(text,match,result)) {
      claim("output.measure",str(match[1].str()));
      claim("output.unit",str(match[2].str()+"_centimetre"));
      claim("output.identity",str("preserve"));
      claim("output.order",str("input_order"));
      claim("output.cardinality",str("one_per_row"));
    } else if (text.size() <= 512 && std::regex_match(text,failure)) {
      claim("output.invalid_input",str("preserve"));
    } else if (text.size() <= 512 && std::regex_match(text,purpose)) {
      claim("purpose",str("row_file"));
    } else {
      review.ask(clause.id+".source","This rectangular-measure requirement remains unresolved: "+clause.statement);
    }
  }
  review.require("input.roles","State the rectangular shape, dimension order and inclusive whole-centimetre bounds.");
  review.require("output.measure","State the rectangular measure, unit and result order.");
  review.require("output.invalid_input","What happens to the existing result if any row is invalid?");
  const auto roles = review.value("input.roles");
  const auto measure = review.value("output.measure").text();
  const bool surface = roles.size()==3 && measure=="total area of all six faces";
  const bool volume = roles.size()==3 && measure=="volume";
  const bool flat = roles.size()==2 && measure=="area";
  if (roles.size() && !measure.empty() && (!(surface || volume || flat) ||
      review.value("output.unit").text() != (volume ? "cubic_centimetre" : "square_centimetre")))
    review.ask("output.measure","The requested measure and units must match the stated rectangular shape.");
  const auto shape = roles.size()==3 ? "[length, width, height]" : "[length, width]";
  if (!review.confirm_wire(answer,std::string(shape)+" as whole centimetres")) return intake;
  auto operands = Json::array(), terms = Json::array();
  const auto domain = review.value("input.range");
  for (const auto &role : roles.items())
    operands.push(object({{"role",role},{"minimum",domain["minimum"]},{"maximum",domain["maximum"]}}));
  const auto term = [&](int coefficient, unsigned omitted) {
    auto powers = Json::array();
    for (unsigned axis=0; axis<roles.size(); ++axis) powers.push(Json::number(axis!=omitted));
    terms.push(object({{"coefficient",Json::number(coefficient)},{"powers",powers}}));
  };
  // A rectangular boundary has two faces for every omitted coordinate.
  if (surface) {
    for (unsigned axis=0; axis<roles.size(); ++axis) term(2,axis);
  } else {
    term(1,roles.size());
  }
  intake.task = object({{"version",str(unllm::integer_polynomial_goal_version)},{"operands",operands},
      {"terms",terms},{"result",str("signed_integer")},{"publication",str("atomic_ordered_rows")}});
  return intake;
}
} // namespace v5
