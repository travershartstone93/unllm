#!/bin/bash
# Runs inside a fresh integrated run directory. Only the local bundle supplies code.
set -euo pipefail
bundle=$1
repo=$(cd "$(dirname "$0")/../../.." && pwd)
planner=${BRICK_PROVIDER_PLANNER:-"$repo/build/native/brick-provider-plan"}
worker=${BRICK_LOGIC_WORKER:-"$repo/build/native/unllm_logic_worker"}
here="$repo/experiments/boilerplate/integrated"
jq --slurpfile row_contracts "$here/row-outcomes.json" -f "$here/public-contracts.jq" \
    "$bundle/providers/contracts.json" > components/contracts.json
"$planner" "$repo" "$worker" components/contracts.json "$bundle/components.json" \
    components/helpers.json calls/interpret/response.json route.json requirements.json "$repo/experiments/boilerplate/integrated/cli-guarantees.json" > components/emission.json
cp components/helpers.json components/picker-helpers.json
jq --slurpfile picks components/picker-helpers.json --slurpfile plans components/emission.json '
    ([$picks[0][].id,$plans[0].providers[].bricks[]]|unique) as $ids |
    [.[]|select(.id as $id|$ids|index($id))]' "$bundle/components.json" > components/helpers.json
"$here/stage-headers.sh" "$bundle"
jq '[.providers[].typed_gaps[]]|INDEX(.name)' components/emission.json > components/typed-gaps.json
