#!/bin/bash
# Runs inside a fresh integrated run directory. Only the local bundle supplies code.
set -euo pipefail
bundle=$1
repo=$(cd "$(dirname "$0")/../../.." && pwd)
planner=${BRICK_PROVIDER_PLANNER:-"$repo/build/native/brick-provider-plan"}
worker=${BRICK_LOGIC_WORKER:-"$repo/build/native/unllm_logic_worker"}
here="$repo/experiments/boilerplate/integrated"
bash "$here/effective-contracts.sh" "$bundle/providers/contracts.json" > components/contracts.json
request_args=()
if jq -e 'any(.[]; has("goal"))' requirements.json >/dev/null; then
    request_args+=(request.txt)
fi
plan() {
    "$planner" "$repo" "$worker" components/contracts.json "$bundle/components.json" \
    components/helpers.json calls/interpret/response.json route.json requirements.json "$here/cli-guarantees.json" "${request_args[@]}"
}
plan > components/emission.json
if jq -e '((.clarifications // {}) + (.interpretation_errors // {}) | length)>0' components/emission.json >/dev/null; then
    jq --slurpfile emission components/emission.json -f "$here/population-handoff.jq" requirements.json > components/population-proposal.json
    if ! jq -e --slurpfile proposal components/population-proposal.json '.==$proposal[0]' requirements.json >/dev/null; then
        cp requirements.json components/original-requirements.json
        mv components/emission.json components/original-emission.json
        cp components/population-proposal.json requirements.json
        plan > components/emission.json
    fi
fi
cp components/helpers.json components/picker-helpers.json
jq --slurpfile picks components/picker-helpers.json --slurpfile plans components/emission.json '
    ([$picks[0][].id,$plans[0].providers[].bricks[]]|unique) as $ids |
    [.[]|select(.id as $id|$ids|index($id))]' "$bundle/components.json" > components/helpers.json
"$here/stage-headers.sh" "$bundle"
jq '[.providers[].typed_gaps[]]|INDEX(.name)' components/emission.json > components/typed-gaps.json
