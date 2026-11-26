#include "modal_scope_graph.h"
#include "unllm/symbolic/semantics.h"

#include <algorithm>
#include <set>

namespace unllm::native::experiment {
namespace {
std::string_view argument(const Predication &ep, const std::string &name) {
  auto it = ep.args.find(name);
  return it == ep.args.end() ? std::string_view{} : it->second;
}

std::string_view property(const Mrs &mrs, std::string_view variable,
                          const std::string &name) {
  auto it = mrs.variables.find(std::string(variable));
  if (it == mrs.variables.end()) return {};
  auto value = it->second.find(name);
  return value == it->second.end() ? std::string_view{} : value->second;
}

// Accept an explicit qeq constraint or a direct label. Conflicting links
// cannot determine a scope edge.
std::string scope_label(const Mrs &mrs, std::string_view handle) {
  if (handle.empty()) return {};
  std::string label;
  for (const auto &constraint : mrs.hcons.items()) {
    if (constraint["hi"].text() != handle) continue;
    if (!label.empty() || constraint["relation"].text() != "qeq") return {};
    label = constraint["lo"].text();
  }
  return label.empty() ? std::string(handle) : label;
}

bool creation(const Predication &ep) {
  static const std::set<std::string> verbs{"write", "create", "generate",
                                           "build", "make"};
  return ep.predicate.find("_v_") != std::string::npos &&
         verbs.contains(lemma(ep.predicate));
}

bool negative(const Predication &ep) {
  return ep.predicate == "neg" || ep.predicate == "_never_a_1";
}

bool modal(const Predication &ep) {
  return ep.predicate == "_can_v_modal" || ep.predicate == "_could_v_modal" ||
         ep.predicate == "_will_v_modal" || ep.predicate == "_would_v_modal";
}

bool polite(const Mrs &mrs, const Predication &ep) {
  return std::any_of(mrs.rels.begin(), mrs.rels.end(), [&](const auto &marker) {
    return (marker.predicate == "polite" || marker.predicate == "_please_a_1") &&
           marker.label == ep.label && argument(marker, "ARG1") == argument(ep, "ARG0");
  });
}

const Predication *scope_event(const Mrs &mrs, const std::string &label,
                               bool root) {
  const Predication *match = nullptr;
  for (const auto &ep : mrs.rels) {
    if (ep.label != label) continue;
    if (root ? argument(ep, "ARG0") != mrs.index
             : !creation(ep) && !negative(ep) && !modal(ep))
      continue;
    if (match) return nullptr;
    match = &ep;
  }
  return match;
}
} // namespace

std::string_view scope_vote(const Mrs &mrs) {
  auto force = property(mrs, mrs.index, "SF");
  auto *ep = scope_event(mrs, scope_label(mrs, mrs.top), true);
  const Predication *modal_event = nullptr;
  bool negated = false;
  std::set<std::string> seen;
  while (ep && seen.insert(ep->label).second) {
    if (creation(*ep)) {
      auto actor = property(mrs, argument(*ep, "ARG1"), "PERS");
      if (actor == "2" && force == "comm" && !modal_event)
        return negated ? "prohibition" : "request";
      if (force != "ques" || !modal_event) return "opaque";
      if (actor == "2") {
        if (polite(mrs, *ep) || polite(mrs, *modal_event))
          return negated ? "prohibition" : "request";
        return "review";
      }
      if ((actor == "1" || actor == "3") &&
          (modal_event->predicate == "_can_v_modal" ||
           modal_event->predicate == "_could_v_modal"))
        return "capability";
      return "opaque";
    }
    if (negative(*ep) && !negated)
      negated = true;
    else if (modal(*ep) && !modal_event)
      modal_event = ep;
    else
      break;
    ep = scope_event(mrs, scope_label(mrs, argument(*ep, "ARG1")), false);
  }
  return "opaque";
}

std::optional<Mrs> confirmed_creation(const Mrs &mrs) {
  if (scope_vote(mrs) != "review") return {};
  const auto *wrapper = scope_event(mrs, scope_label(mrs, mrs.top), true);
  if (!wrapper || (wrapper->predicate != "_can_v_modal" &&
                   wrapper->predicate != "_could_v_modal"))
    return {};
  const auto complement = argument(*wrapper, "ARG1");
  const auto *action = scope_event(mrs, scope_label(mrs, complement), false);
  if (!action || !creation(*action) || argument(*action, "ARG0").empty())
    return {};

  // A peer at the outer label or a reference to the modal may constrain it.
  // The answer cannot discharge any such relation.
  for (const auto &ep : mrs.rels) {
    if (&ep == wrapper) continue;
    if (ep.label == wrapper->label) return {};
    for (const auto &[role, value] : ep.args)
      if (role != "CARG" && (value == mrs.index || value == mrs.top ||
                             value == wrapper->label))
        return {};
  }
  for (const auto &link : mrs.icons.items())
    if (link["left"].text() == mrs.index || link["right"].text() == mrs.index)
      return {};

  auto links = Json::array();
  for (const auto &link : mrs.hcons.items()) {
    if (link["hi"].text() == mrs.top) continue;
    if (link["lo"].text() == wrapper->label) return {};
    links.push(link);
  }
  auto projected = mrs;
  projected.hcons = links;
  projected.top = complement;
  projected.index = argument(*action, "ARG0");
  auto event = projected.variables.find(projected.index);
  if (event == projected.variables.end()) return {};
  event->second["SF"] = "comm";
  projected.rels.erase(projected.rels.begin() + (wrapper - mrs.rels.data()));
  return projected;
}
} // namespace unllm::native::experiment
