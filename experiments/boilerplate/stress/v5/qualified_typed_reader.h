#pragma once

#include "prepared_typed_projection.h"

namespace v5 {
Json lookup_qualified_typed_reader(const binding_admission::Package &package, const Json &task);
PreparedTypedProjection prepare_qualified_typed_reader(const binding_admission::Package &package,
                                                       const Json &selection);
} // namespace v5
