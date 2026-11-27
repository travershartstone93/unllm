#pragma once
#include "transfer_support.h"

namespace v5 {
inline Json map_measurement_errors(const Json &map, const Json &errors,
                                   const std::string &source_sha256) {
  const auto file = required_text(map, "file");
  check(source_sha256 == required_text(map, "file_sha256"),
        "Source map does not apply to the generated file");
  check(errors["version"].text() == "2.1.0" && errors["runs"].is_array() &&
            errors["runs"].size() == 1,
        "Expected one GCC SARIF diagnostic run");
  const auto results = errors["runs"].at(0)["results"];
  check(results.is_array(), "Expected structured compiler results");
  auto mapped = Json::array();
  for (const auto &diagnostic : results.items()) {
    if (diagnostic["level"].text() != "error") continue;
    const auto locations = diagnostic["locations"];
    check(locations.is_array() && locations.size(),
          "Compiler error has no source location");
    const auto site = locations.at(0)["physicalLocation"];
    const auto message = required_text(diagnostic["message"], "text");
    const auto produced = required_text(map["producer"]["port"], "role");
    const auto required = required_text(map["consumer"]["required_port"], "role");
    check(site["artifactLocation"]["uri"].text() == file &&
              map["line"].is_integer() && map["line"].integer() > 0 &&
              site["region"]["startLine"].is_integer() &&
              site["region"]["startLine"].integer() == map["line"].integer() &&
              message.find(produced) != std::string::npos && message.find(required) != std::string::npos,
          "Unexpected compiler error at the typed measurement connection");
    auto item = map.clone();
    item.set("diagnostic", diagnostic);
    mapped.push(item);
  }
  check(mapped.size() > 0, "No compiler error at the typed measurement connection");
  return mapped;
}
} // namespace v5
