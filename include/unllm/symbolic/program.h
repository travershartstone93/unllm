#pragma once
#include "expression.h"
#include "inference.h"
#include <optional>
namespace unllm::native {
struct Step {
  std::string op;
  std::optional<Expr> expr;
  bool descending = false;
  Json data() const;
};
struct Program {
  static constexpr int max_sum_decimal_places = 6;
  std::string input, output = "values", invalid = "error",
                     name = "process_data";
  std::optional<int> output_decimal_places;
  std::vector<Step> steps;
  std::vector<std::string> assumptions;
  static Program from(const Json &data);
  Json data() const;
  char output_separator() const { return output == "sum_count" ? ' ' : '\t'; }
};
struct Catalog {
  Json facts = Json::array(), relations = Json::array();
};
Catalog stream_catalog();
Json plan(const Program &program, NativeEngine &native, Deadline deadline);
} // namespace unllm::native
