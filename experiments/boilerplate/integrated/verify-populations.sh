# Sourced by the integrated runner. Check the two meanings of each newly
# interpreted population against the same visible evaluator before delivery.
population_question() {
    jq -n --arg question "$1" '{passed:false,completed_at:"clarify",stage5_used:false,question:$question}' > result.json
    status clarify "$1"
    exit 2
}

verify_populations() {
    [[ -f requirements.json ]] || return 0
    local paths count
    paths=$(jq -c '[to_entries[] as $role | ($role.value.goal.predicates // []) | to_entries[] |
        select(.value | has("population")) |
        {role:$role.key,meaning:(.value|{field,comparison,literal,population}),path:[$role.key,"goal","predicates",.key]}]
        | group_by([.role,.meaning]) | map(map(.path))' requirements.json)
    count=$(jq length <<< "$paths")
    (( count )) || return 0
    (( count <= 2 && gaps == 0 )) || population_question "Please confirm the candidate population for each condition before this program can be verified."
    local mask combinations=$((1 << count)) trial tag
    local -a winners=()
    mkdir population-checks
    echo "$paths" > population-checks/predicates.json
    # Keep numeric binding identical across every competing population.
    jq --slurpfile emission components/emission.json --slurpfile spec "$spec" '
      reduce $emission[0].providers[] as $p (.;
        $spec[0].roles[$p.slot].id as $role | $p.grounding.winner.rank_field as $field |
        if ($field|type)=="string" and any(.[$role].goal.predicates[]?;has("population"))
        then .[$role].goal.ranking_field=$field else . end)' requirements.json > population-checks/bound-requirements.json
    # A simulated opposite still has to run against the examples. Pin its
    # source span if it contradicts a proven antecedent and forbid publishing it.
    jq --slurpfile spec "$spec" '[.providers[] | . as $p | .grounding.winner as $w |
       ($w.required_predicate_scopes // {} | to_entries[]) as $scope |
       {role:$spec[0].roles[$p.slot].id, path:($scope.key|split("/")|last|tonumber),
        population:(if $scope.value=="input_row" then "candidates" else "winner" end),
        quote:$w.quote, occurrence:(if $w.byte_start < $w.tie_reference_start then 1 else 2 end)}]' \
       components/emission.json > population-checks/source-obligations.json
    for (( mask=0; mask<combinations; mask++ )); do
        if (( mask == 0 )); then
            tag=initial
            build_program > initial-build.log 2>&1 || population_question "The proposed population could not be built for comparison."
            verify initial
        else
            tag="population-$mask"
            trial="population-checks/$mask"
            mkdir -p "$trial/calls/interpret" "$trial/components"
            cp request.txt "$trial/"
            cp "$spec" "$trial/calls/interpret/response.json"
            cp components/input-route.json "$trial/route.json"
            cp components/input-route.json "$trial/components/input-route.json"
            cp components/picker-helpers.json "$trial/components/helpers.json"
            jq --argjson paths "$paths" --argjson mask "$mask" '
                reduce range($paths|length) as $i (.;
                  if (($mask / pow(2;$i) | floor) % 2) == 1 then
                    reduce $paths[$i][] as $path (.; getpath($path) as $p | setpath($path; $p +
                      (if $p.population=="candidates" then {population:"winner",if_best_fails:"omit_group"}
                       else {population:"candidates",if_best_fails:"use_alternative"} end)))
                  else . end)' population-checks/bound-requirements.json > "$trial/requirements.json"
            jq --slurpfile req "$trial/requirements.json" '[.[] | select(
                $req[0][.role].goal.predicates[.path].population != .population)]' \
                population-checks/source-obligations.json > "$trial/source-conflicts.json"
            if jq -e 'length>0' "$trial/source-conflicts.json" >/dev/null; then
                jq --slurpfile conflicts "$trial/source-conflicts.json" '
                  reduce $conflicts[0][] as $c (.; .[$c.role].goal.evidence |=
                    (map(select(.path!="/winner" and (.path|startswith("/winner/")|not))) +
                      [{path:"/winner",quote:$c.quote,occurrence:$c.occurrence}]))' \
                  "$trial/requirements.json" > "$trial/counterexample.json"
                mv "$trial/counterexample.json" "$trial/requirements.json"
            fi
            if ! (cd "$trial" && "$here/assemble.sh" "$b19" && [[ $(<assembly-gaps.json) == 0 ]] && build_program) > "$trial/build.log" 2>&1; then
                population_question "A competing population could not be built. Which rows should qualify?"
            fi
            verify "$tag" "$run/$trial/project/converter"
            jq -e --slurpfile original initial-checks.json '(.checks|keys)==($original[0].checks|keys)' "$tag-checks.json" >/dev/null ||
                { status harness_error "$tag"; exit 2; }
        fi
        if passes "$tag-checks.json"; then
            winners+=("$mask")
        elif ! jq -e 'any(.checks[]; .pass_==false and .exit==0)' "$tag-checks.json" >/dev/null; then
            population_question "A competing program failed to execute cleanly. Which rows should qualify?"
        fi
    done
    jq -n --argjson candidates "$combinations" --args '{tested:$candidates,passing_masks:($ARGS.positional|map(tonumber))}' "${winners[@]}" > population-checks/decision.json
    if (( ${#winners[@]} == 0 )); then
        jq -n '{passed:false,completed_at:"requires_verification",stage5_used:false,checks_passed:false,
            reason:"Every tested population failed a visible example. Check the ranking, tie rule and output fields.",
            comparison:"population-checks/decision.json"}' > result.json
        status failed no_matching_population
        exit 2
    fi
    (( ${#winners[@]} == 1 )) || population_question "Which rows should qualify? Supply an example where the highest-ranked row fails the condition and another row passes."
    mask=${winners[0]}
    if (( mask == 0 )); then
        assess_candidate initial deterministic false
    else
        if jq -e 'length>0' "population-checks/$mask/source-conflicts.json" >/dev/null; then
            population_question "The examples contradict the stated filter. Is it applied before or after choosing the winner?"
        fi
        publish_reassembly "population-checks/$mask" population-original
        assess_candidate "population-$mask" population_resolution false
    fi
}
