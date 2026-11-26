# A scoped first answer states the consequence of a disqualified winner.
# If the original binder refused that role, carry that decision into the
# executable comparison. Keep its cited clause, field, literal and all other
# obligations. The original answer remains in calls/interpret.
($emission[0] | (.clarifications // {}) + (.interpretation_errors // {})) as $issues |
with_entries(.key as $role |
  if ($issues | has($role)) and (.value.goal.predicates | type == "array") then
    .value.goal.predicates |= map(
      if has("population") then .
      elif has("subject") and has("test") and (.if_best_fails|IN("use_alternative","omit_group")) then
        .population = (if .if_best_fails=="use_alternative" then "candidates" else "winner" end)
        | del(.subject,.test)
      else . end)
  else . end)
