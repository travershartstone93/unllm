#pragma once

#include "bulk_acceptance.h"
#include <optional>

namespace v5::novelty {
using bulk_acceptance::b;
using bulk_acceptance::n;
using bulk_acceptance::s;
using binding_admission::object;

struct Probe {
  Json arguments, value, evidence;
  std::string protocol, outcome;
  double radius = 0;
};

struct Record {
  std::string id, origin, operation, anchor, fingerprint, profile, evidence_state;
  Json domain, provenance;
  std::set<std::string> aliases;
  std::vector<Probe> probes;
};

std::string normalized(std::string value);
void add_alias(Record &record, const Json &name);
std::optional<double> hex64(const Json &value);
Json audit(const Json &policy);
std::vector<Record> load_records(const Json &policy, Json &sources);
Json compare_records(const std::vector<Record> &records, std::size_t minimum_matches);
} // namespace v5::novelty
