#pragma once

#include "unllm/symbolic/common.h"
#include <cstdint>
#include <optional>

namespace unllm::native {
inline constexpr char ascii_byte_records[] = "ascii_byte_records";

struct RecordDomainFacts {
  bool excludes_nul = false;
  std::optional<std::int64_t> upper;
  bool seven_bit = false;
};

inline bool record_domain_implies(const RecordDomainFacts &given,
                                  const RecordDomainFacts &required) {
  return (!required.excludes_nul || given.excludes_nul) &&
         (!required.upper || (given.upper && *given.upper <= *required.upper)) &&
         (!required.seven_bit || given.seven_bit);
}

inline RecordDomainFacts record_guard_facts(const Json &guard) {
  if (guard.null()) return {};
  RecordDomainFacts facts;
  if (guard.is_object()) {
    fields_only(guard, {"max_bytes"});
    const auto bytes = guard["max_bytes"];
    if (!bytes.is_integer() || bytes.integer() < 0)
      throw Unsupported("Expected a nonnegative per-record byte limit");
    facts.upper = bytes.integer();
  } else if (guard.is_string() && guard.text() == ascii_byte_records) {
    facts.seven_bit = true;
  } else {
    throw Unsupported("Unsupported runtime record guard");
  }
  return facts;
}

// The checked value is the reader's result. Its immediate argument edges are
// the next call in a linear chain or all branches of the ordered collector.
// Results of those calls carry no inherited domain proof.
inline Json record_guard_flow(const Json &guard, const Json &steps,
                              bool shared_reader, const std::string &value) {
  const auto predicate = record_guard_facts(guard);
  if (guard.null()) return {};
  if (!steps.is_array() || steps.size() < (shared_reader ? 3 : 2))
    throw Unsupported("A record guard needs a reader and a consumer");
  const auto reader = steps.at(0);
  const auto from = required_text(reader, "from");
  if ((from != "in:text/plain" && from != "in:application/zip") ||
      required_text(reader, "to") != "strings")
    throw Unsupported("A record guard needs a file reader that supplies string records");
  (void)required_text(reader, "provider");
  auto consumers = Json::array();
  const auto end = shared_reader ? steps.size() - 1 : 2;
  for (std::size_t index = 1; index < end; ++index) {
    const auto consumer = steps.at(index);
    if (required_text(consumer, "from") != "strings")
      throw Unsupported("A guarded argument must consume the checked string records");
    const auto provider = required_text(consumer, "provider");
    auto edge = Json::object();
    edge.set("step", Json::number(index));
    edge.set("provider", Json::string(provider));
    edge.set("input_port", consumer["from"]);
    edge.set("argument_index", Json::number(0));
    edge.set("value", Json::string(value));
    consumers.push(edge);
  }
  auto flow = Json::object();
  flow.set("predicate", guard);
  flow.set("scope", Json::string(predicate.upper ? "byte_size_of_every_record"
                                                 : "every_byte_of_every_record"));
  flow.set("failure", Json::string("reject_before_consumer"));
  flow.set("reader_step", Json::number(0));
  flow.set("reader", reader);
  flow.set("checked_value", Json::string(value));
  flow.set("consumers", consumers);
  return flow;
}
} // namespace unllm::native
