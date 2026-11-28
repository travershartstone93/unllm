#pragma once
#include "transfer_support.h"
#include <set>
#include <sqlite3.h>

namespace v5 {
using CategoryRows = std::set<Args>;
Json category_discovery_readback(const fs::path &root, const Json &manifest, sqlite3 *db,
                                  const CategoryRows &bindings, const CategoryRows &facets,
                                  const Json &class_contracts, const fs::path &work);
Json class_category_expectations(const Json &contracts, const Json &vocabulary);
}
