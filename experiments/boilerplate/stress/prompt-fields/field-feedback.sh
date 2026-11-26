#!/bin/bash
# Render a second-attempt prompt fragment from the failed interpretation, the
# native planner's error, and the published interfaces of already listed effects.
set -euo pipefail
spec=$1 errors=$2 vocabulary=$3 contracts=$4
cat <<'TEXT'
The previous translation was rejected. The compiler messages and the previous report are below. Use the original English and the input file description as the source of truth. Return one complete corrected CLI object on this turn.
For a grouped report, columns are the actual input fields in source order. A bare string used as a result expression must be a grouping key. Refer to a calculated value by its supported expression wherever used. Ascertain whether the calculation needs a prior row, a transformed source value, a difference, or another operation outside the report grammar. Adding an invented field to columns cannot compute its value.
When the source or computation needs the operations interface, give each destination a requirement containing operations, runtime and uncovered. Work from the requested result back to its inputs to identify the necessary transformations, then list the operations in execution order. The type connections below describe the public operations in the dictionary. Each result must feed an operation or a writer accepting that type. Automatic readers and writers only handle the listed type connections; they cannot invent a missing transformation or select which fields form a line. Supply every argument with the spelling and type specified in the dictionary. Include in uncovered only English obligations that the chosen operations and runtime leave unfulfilled.
One output file is one role with multiple:false, even when the file contains many rows. An empty-file convention does not add a destination. A general deferral is unavailable on this final attempt.
TEXT
jq -nc --slurpfile spec "$spec" --slurpfile verdict "$errors" --slurpfile v "$vocabulary" --slurpfile c "$contracts" '
   $spec[0] as $s | $verdict[0].interpretation_errors as $e | $v[0].outcomes as $ops |
   ($s.roles|map(.output_type)) as $mime |
   {previous_input_type:$s.input_type, rejected:[$s.roles[] | .id as $id | select($e[$id] != null) |
      {message:$e[$id],report:($s.requirements[$id].report // .requirement.report)}],
    public_connections:([$c[0].providers[] | . as $p | select(.effect!=null and ($ops|has($p.effect))) |
      {name:.effect,from:.from,to:.to}]|unique),
    automatic_connections:([$c[0].providers[] | select(.effect==null) |
      select(.from==("in:"+$s.input_type) or (.to as $to | any($mime[]; $to==("out:"+.)))) |
      {from,to}]|unique)}'
