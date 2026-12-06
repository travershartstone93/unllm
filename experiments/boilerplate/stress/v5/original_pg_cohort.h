#pragma once
#include "relational_reference.h"
#include <libpq-fe.h>

namespace v5::relational_reference::pg_cohort {
using ArchiveContents = std::map<std::string, std::string>;

const std::map<std::string, Oid> &types();
std::string encode(const std::string &type, const Json &value);
Json decode(const std::string &type, std::string_view bytes);
Json domain_values(const std::string &type);
Json projection(const Json &policy, const Json &source, const ArchiveContents &src, const ArchiveContents &bin);
Json cases(const Json &scope, const Json &fresh, std::uint64_t seed);
Json duckdb_witnesses(const Json &handoff, const Json &scope);
Json literal_witnesses(const Json &witnesses, const Json &scope, const Json &source, const ArchiveContents &signed_members);
Json observe(PGconn *db, const Json &operation, const Json &arguments);
void write_ledger(const Json &reference, const Json &policy, const fs::path &root);
} // namespace v5::relational_reference::pg_cohort
