// Included by the generated, catalog-specific probe. Runs inside bubblewrap.
// The generated driver supplies only reviewed unary string-sequence callables.
#pragma once
#include <iostream>
#include <string>
#include <vector>
using Records = std::vector<std::string>;
using Unary = Records (*)(const Records &);

inline int serve_operations(const std::vector<Unary> &operations) {
  using Json = unllm::json::Value;
  for (std::string line; std::getline(std::cin, line);) {
    const auto request = Json::parse(line);
    const auto apply = operations.at(request["index"].integer());
    auto results = Json::array();
    for (const auto &sample : request["samples"].items()) {
      Records records;
      for (const auto &text : sample.items())
        records.push_back(text.text());
      auto output = Json::array();
      for (const auto &text : apply(records))
        output.push(Json::string(text));
      results.push(output);
    }
    std::cout << results.dump() << std::endl;
  }
  return 0;
}
