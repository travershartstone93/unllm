#!/bin/bash
set -euo pipefail
here=$(dirname "$0")
jq --slurpfile row_contracts "$here/row-outcomes.json" -f "$here/public-contracts.jq" "$1" |
    jq --slurpfile sources "$here/row-sources.json" '
      .providers |= map(. as $p | $sources[0][$p.effect // ""] as $s |
        if $p.row_source == null and $s != null and $p.call == $s.call and
           $p.from == ("in:" + $s.input) and $p.to == "rows" and $p.args == ["fields"]
        then .row_source = ($s | del(.call,.input)) else . end)'
