# Early mined catalogs exposed these string arguments without their value domains.
# Match the actual provider and retain any richer contracts supplied by a newer catalog.
reduce ($row_contracts[0] | to_entries[]) as $entry (.;
  $entry.key as $name | $entry.value as $detail |
  if any(.providers[]; .effect == $name and .call == $detail.call)
  then .public_sequence = ((.public_sequence // []) + [$name] + ($detail.companions // []) | unique)
     | .outcomes[$name] |= (
         .meaning = (if (.parameters | any(.[]; type == "object")) then .meaning else $detail.meaning end)
         | .parameters |= with_entries(
             if .value == "text" and $detail.parameters[.key] != null
             then .value = $detail.parameters[.key] else . end))
  else . end)
