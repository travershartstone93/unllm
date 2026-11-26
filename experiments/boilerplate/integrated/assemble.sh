#!/bin/bash
# Assemble an executable's sources in the current work directory from a fixed
# route, selected helpers and effective requirements. No interpretation or editing.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
b19=$1
root=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}
spec=calls/interpret/response.json
status() { jq -cn --arg stage "$1" --arg detail "$2" '{stage:$stage,detail:$detail}' >> steps.jsonl; }
cp -R "$b19/bricks" .
cp "$b19/library.txt" library.txt
if [[ -f components/helpers.json ]]; then
    while IFS= read -r header; do
        [[ $header =~ ^[a-zA-Z0-9_-]+\.hpp$ && ! -e bricks/$header ]] || exit 2
        cp "$BRICK_COMPONENT_CATALOG/headers/$header" "bricks/$header"
    done < <(jq -r '[.[].header]|unique[]' components/helpers.json)
fi
status assemble started
if [[ -f components/helpers.json ]]; then
    if [[ -f $BRICK_COMPONENT_CATALOG/providers/contracts.json ]]; then
        status provider_plan started
        "$here/provider-stage.sh" "$BRICK_COMPONENT_CATALOG"
        if jq -e '(.clarifications|length)>0' components/emission.json >/dev/null; then
            jq '{passed:false,completed_at:"clarify",stage5_used:false,clarifications}' components/emission.json > result.json
            status clarify "Ambiguous source fields"
            exit 2
        fi
        if jq -e '(.interpretation_errors|length)>0' components/emission.json >/dev/null; then
            jq '{passed:false,completed_at:"invalid_interpretation",stage5_used:false,
                interpretation_errors}' components/emission.json > result.json
            status failed invalid_interpretation
            exit 2
        fi
    else
        component_emitter=${COMPONENT_EMITTER:-"$(dirname "$PICKER")/brick-component-emit"}
        if [[ -z ${COMPONENT_EMITTER:-} && ! -x $component_emitter ]]; then
            component_emitter="$root/experiments/boilerplate-B28/tools/brick-component-emit"
        fi
        [[ -x $component_emitter ]] || { echo "Build brick-component-emit or set COMPONENT_EMITTER to its path" >&2; exit 2; }
        "$component_emitter" "$here/wiring-operations.json" components/helpers.json "$spec" route.json wiring.json > components/emission.json
    fi
    while IFS= read -r slot; do
        fn="component_$slot"
        jq -er --argjson slot "$slot" '.providers[]|select(.slot==$slot)|.source' components/emission.json > "bricks/$fn.hpp"
        packages=$(jq -r --argjson slot "$slot" --slurpfile helpers components/helpers.json '
            .providers[]|select(.slot==$slot)|.bricks as $ids |
            [$helpers[0][]|select(.id as $id|$ids|index($id))|.packages[]]|unique|join(",")' components/emission.json)
        jq -r --arg fn "$fn" --arg pkgs "${packages:--}" --argjson slot "$slot" \
            '"\($fn) \($fn) \($fn).hpp \($pkgs) : \(.args[0]) \(.args[$slot+1])"' route.json >> library.txt
        jq --arg fn "$fn" --argjson slot "$slot" '
            .goals[$slot]=$fn | .rows[$slot] += {bound:true,provider:$fn,adapter:{output:.args[$slot+1]}}' route.json > route.new
        mv route.new route.json
    done < <(jq -r '.providers[].slot' components/emission.json)
fi
contract() { jq -r '"args "+(.args|join(" ")),"want "+(.goals|join(" "))'; }
# Check whether each selected high-level brick can obtain its smaller providers.
# Preserve failed goals and their CLI slots for the optional editor.
mkdir probes
while IFS= read -r slot; do
    jq --argjson i "$slot" '.goals=[.goals[$i]]' route.json | contract > "probes/$slot.txt"
    if ! "$b19/emit" library.txt "probes/$slot.txt" "probes/$slot" 2>"probes/$slot.log"; then
        jq --argjson i "$slot" --rawfile why "probes/$slot.log" \
           '.rows[$i] += {bound:false,reason:$why} | .goals[$i]="missing_\($i)"' route.json > route.new
        mv route.new route.json
    fi
done < <(jq -r '.rows|to_entries[]|select(.value.bound)|.key' route.json)
contract < route.json > contract.txt
gaps=$(jq '[.rows[]|select(.bound==false)]|length' route.json)
if [[ -f components/typed-gaps.json ]]; then
    gaps=$((gaps + $(jq 'length' components/typed-gaps.json)))
fi
if (( gaps )); then
    printf '#pragma once\n#include <stdexcept>\n' > bricks/gaps.hpp
    if [[ -f components/typed-gaps.json ]] && jq -e 'length>0' components/typed-gaps.json >/dev/null; then
        echo '#include "provider_types.hpp"' >> bricks/gaps.hpp
        jq -r '.[]|.signature + " { throw std::runtime_error(\"Unimplemented interface\"); }"' components/typed-gaps.json >> bricks/gaps.hpp
    fi
    while IFS= read -r slot; do
        echo "inline void missing_$slot(const char* input_path, const char* output_path) { throw std::runtime_error(\"Missing role $slot\"); }" >> bricks/gaps.hpp
        jq -r --argjson i "$slot" '"missing_\($i) missing_\($i) gaps.hpp - : "+.args[0]+" "+.args[$i+1]' route.json >> library.txt
    done < <(jq -r '.rows|to_entries[]|select(.value.bound==false)|.key' route.json)
fi
"$b19/emit" library.txt contract.txt project
echo "$gaps" > assembly-gaps.json
