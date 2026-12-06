#pragma once

#include "binding_qualification.h"

namespace v5 {

inline Json reviewed_bulk_frame_union(const binding_admission::Package &catalog, std::size_t later_members = 0) {
  const auto interface = catalog.manifest["interfaces"]["bulk_frame_union"];
  if (interface.null()) return {};
  constexpr auto schema = "unllm.bulk-frame-union/1";
  constexpr auto record = "evidence/bulk-frame-union/review.json";
  check(interface["version"].text() == schema && interface["record"].text() == record &&
            catalog.manifest["status"].text() == "local additive staged review",
        "Unsupported reviewed bulk-frame union interface");
  const auto review = catalog.json(record);
  check(review["schema"].text() == schema &&
            review["production_activation"].is_boolean() && !review["production_activation"].flag() &&
            review["qualification_attempts"].integer(-1) == 0 &&
            review["proposal"]["sha256"].text() == required_text(interface, "proposal_sha256") &&
            review["base"]["sha256"].text() == required_text(interface, "base_sha256") &&
            review["members"].is_array() && review["members"].size() > 0 &&
            review["exact_count"].integer(-1) >= 0 && review["exact_count"].integer(-1) +
                static_cast<std::int64_t>(later_members) ==
                static_cast<std::int64_t>(catalog.json("qualified-bindings.json")["records"].size()),
        "Reviewed bulk-frame union differs from its manifest or exact binding view");
  return review;
}

inline void verify_frame_union_return(const binding_admission::Package &catalog,
    const std::string &pin, const Json &frame_return, const Json &union_return) {
  const auto review = reviewed_bulk_frame_union(catalog);
  const auto selected = union_return["catalog"];
  check(!review.null() && union_return["schema"].text() == "unllm.bulk-frame-union-return/1" &&
            union_return["status"].text() == "verified" &&
            union_return["production_activation"].is_boolean() && !union_return["production_activation"].flag() &&
            selected["path"].text() == catalog.root.string() && selected["sha256"].text() == pin &&
            canonical(review["base"]) == canonical(frame_return["catalog"]) &&
            canonical(review["base"]) == canonical(union_return["base"]) &&
            canonical(review["source"]) == canonical(union_return["bulk_source"]) &&
            canonical(review["proposal"]) == canonical(union_return["proposal"]) &&
            canonical(review["decision"]) == canonical(union_return["decision"]) &&
            canonical(review["bulk_terminal"]) == canonical(union_return["measured_receipt"]) &&
            review["exact_count"].integer(-1) == union_return["exact_bindings"].integer(),
        "Installed frame union return crossed its checked stage, base or authority");
}

} // namespace v5
