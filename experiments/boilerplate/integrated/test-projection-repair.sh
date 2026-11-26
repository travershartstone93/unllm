#!/bin/bash
# Exercise the native projection decision using the development harness format.
set -euo pipefail
planner=$(realpath "$1")
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"

cat > spec.json <<'JSON'
{"artifact":{"kind":"cli"},"input_type":"text/tab-separated-values",
 "roles":[{"id":"services","content":"whole","output_type":"text/plain","multiple":false}]}
JSON
cat > requirements.json <<'JSON'
{"services":{"report":{
    "columns":["service","ticket"],"group_by":["service"],
    "select":["service",{"last_position":true},{"count":"*"}],
    "order_by":[{"value":{"last_position":true},"direction":"desc"}]
  },"uncovered":[]}}
JSON
cat > checks.json <<'JSON'
{"checks":{
  "ordinary":{"pass_":false,"exit":0,"observed":[["billing\t8\t2","search\t6\t3"]],
                                    "expected":[["billing\t2","search\t3"]]},
  "empty":{"pass_":true,"exit":0}
}}
JSON

decision() {
    "$planner" check-projection spec.json "${1:-requirements.json}" "${2:-checks.json}" > decision.json
}

# Remove only the middle field; the final printed count is required.
decision
jq -e '.decision=="repair" and .role=="services" and .slot==0 and .index==1' decision.json >/dev/null

# An empty, required last field still counts as a printed column.
jq '.services.report.columns=["service","owner"] | .services.report.select[2]={"last":"owner"}' requirements.json > owner.json
cat > empty-owner.json <<'JSON'
{"checks":{"ordinary":{"pass_":false,"exit":0,"observed":[["billing\t8\t"]],"expected":[["billing\t"]]}}}
JSON
decision owner.json empty-owner.json
jq -e '.decision=="repair" and .index==1' decision.json >/dev/null

# The same interpretation and sort can correctly print the row position as well.
echo '{"checks":{"ordinary":{"pass_":true,"exit":0},"empty":{"pass_":true,"exit":0}}}' > pass.json
decision requirements.json pass.json
jq -e '.decision=="skip"' decision.json >/dev/null

# The candidate produced data but no expected output was supplied.
echo '{"checks":{"ordinary":{"pass_":false,"exit":0},"empty":{"pass_":true,"exit":0}}}' > no-oracle.json
decision requirements.json no-oracle.json
jq -e '.decision=="clarify" and (.question|type=="string" and length>0)' decision.json >/dev/null

# Both count and position are used for sorting. When their values coincide,
# observed output cannot establish which one the user wants to keep.
jq '.services.report.order_by += [{"value":{"count":"*"},"direction":"asc"}]' requirements.json > two-keys.json
cat > tied.json <<'JSON'
{"checks":{"ordinary":{"pass_":false,"exit":0,"observed":[["billing\t1\t1"]],"expected":[["billing\t1"]]}}}
JSON
decision two-keys.json tied.json
jq -e '.decision=="clarify"' decision.json >/dev/null

# A second example with different values disambiguates exactly one deletion.
jq --slurpfile other checks.json '.checks.distinguishing=$other[0].checks.ordinary' tied.json > distinguished.json
decision two-keys.json distinguished.json
jq -e '.decision=="repair" and .index==1' decision.json >/dev/null

# An unrelated failing fixture cannot be explained away by one matching row.
jq '.checks.other={pass_:false,exit:0,observed:[["billing\t8\t2"]],expected:[["search\t2"]]}' checks.json > conflict.json
decision requirements.json conflict.json
jq -e '.decision!="repair"' decision.json >/dev/null

# Dropping count would fit the output bytes, but it is not a sort key.
jq '.checks.ordinary.expected=[["billing\t8","search\t6"]]' checks.json > non-sort.json
decision requirements.json non-sort.json
jq -e '.decision!="repair"' decision.json >/dev/null

# A change in the second output must preserve the first one byte for byte.
jq '.roles=[(.roles[0] + {id:"summary"}),.roles[0]]' spec.json > multi.json
mv multi.json spec.json
jq '.summary=.services | .summary.report.select=["service"]' requirements.json > two-goals.json
jq '.checks.ordinary.observed |= [["summary"]] + . |
    .checks.ordinary.expected |= [["summary"]] + .' checks.json > two-outputs.json
decision two-goals.json two-outputs.json
jq -e '.decision=="repair" and .slot==1 and .role=="services" and .index==1' decision.json >/dev/null
jq '.checks.ordinary.observed[0]=["different"]' two-outputs.json > two-failures.json
decision two-goals.json two-failures.json
jq -e '.decision!="repair"' decision.json >/dev/null
