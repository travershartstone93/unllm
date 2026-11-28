#pragma once
#include "category_discovery_readback.h"

namespace v5 {
Json category_rebuild_comparison(const fs::path &root, const std::string &pin, const Json &manifest,
                                 const Json &discovery, const CategoryRows &bindings, const CategoryRows &facets,
                                 const Json &class_contracts, const fs::path &work, const Args &rebuilds);
}
