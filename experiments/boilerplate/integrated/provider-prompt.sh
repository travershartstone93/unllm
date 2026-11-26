#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
source "$here/report-options.sh"
bundle=$1
contracts="$bundle/providers/contracts.json"
"$here/vocabulary.sh" "$contracts" request.txt | jq --arg mode "${2:-auto}" --arg enabled "$BRICK_GROUNDED_REPORT" --slurpfile catalog <(bash "$here/effective-contracts.sh" "$contracts") --slurpfile physical "$here/row-outcomes.json" '
  if .outcomes.group_rows then
    .group_report = {inputs:["text/tab-separated-values","text/csv","application/json"],
                     planner_operations:($physical[0]|keys)}
    | if $enabled=="1" and $mode=="auto" then
        .group_report.grounded = true
        | .group_report.sources = [$catalog[0].providers[] | select(.row_source != null) |
          {input:(.from | sub("^in:";"")), description:.row_source.description, fields:.row_source.fields}]
        | .group_report.inputs += [.group_report.sources[].input]
      else . end
    | ((.format_hints // []) - ["text/plain"]) as $formats
    | .group_report.inputs as $supported
    | .group_report.first = ($mode=="auto" and ($formats|length)>0 and
          (if .group_report.grounded then any($formats[]; . as $f | $supported|index($f)!=null)
           else ($formats-$supported|length)==0 end))
    | . as $v
    # Preserve the legacy dictionary when a reader for another row format is in scope.
    | if .group_report.first then .outcomes = {}
      elif any($catalog[0].providers[]; . as $p | .to=="rows" and (.from|startswith("in:"))
             and $p.effect!=null and ($v.outcomes|has($p.effect))
             and ($v.group_report.inputs|index($p.from|sub("^in:";"")))==null)
      then . else .outcomes |= delpaths([$v.group_report.planner_operations[] | [.]]) end
  else . end' > vocabulary.json
profile=$(jq -er '.profile' vocabulary.json)
if jq -e '.group_report' vocabulary.json >/dev/null; then
    if jq -e '.group_report.first and .group_report.grounded' vocabulary.json >/dev/null; then
        # The shorter contract describes directly declared table columns.
        # Specialized readers expose derived fields and their own guarantees.
        if [[ $BRICK_ROW_CHOICE == 1 ]] && jq -e '
            .format_hints as $h | .group_report.sources as $sources |
            any($h[]; IN("text/tab-separated-values","text/csv","application/json")) and
            all($sources[].input; . as $mime | $h | index($mime)==null)' vocabulary.json >/dev/null; then
            guide="$here/interpret-row.txt"
            if [[ $BRICK_PREDICATE_SCOPE == 1 ]]; then
                guide="$here/interpret-predicate.txt"
                jq --arg words "$BRICK_SOURCE_WORDS" '.group_report.predicate_scope=true |
                    if $words=="1" then .group_report.source_words=true else . end' vocabulary.json > vocabulary-scope.json
                mv vocabulary-scope.json vocabulary.json
            fi
            hint=$(jq -r '.group_report.inputs as $inputs |
                [.format_hints[]? | select(. as $f | $inputs|index($f))] | unique |
                if length==1 then .[0] else "source MIME type" end' vocabulary.json)
            print_guide() {
                jq -nr --rawfile guide "$1" --arg hint "$hint" '$guide | split("INPUT_MIME") | join($hint)'
            }
            print_guide "$guide"
            if [[ $BRICK_RANK_TIES == 1 ]]; then cat "$here/interpret-ties.txt"; fi
            if [[ $BRICK_PREDICATE_SCOPE == 1 ]]; then
                if [[ $BRICK_REPORT_VALUES == 1 ]]; then
                    print_guide "$here/interpret-values.txt"
                else
                    cat "$here/interpret-aggregate.txt"
                fi
                if [[ $BRICK_SOURCE_WORDS == 1 ]]; then
                    planner=${BRICK_PROVIDER_PLANNER:-"$here/../../../build/native/brick-provider-plan"}
                    "$planner" source-words request.txt > source-words.json
                    cat "$here/interpret-words.txt"
                    echo 'Numbered words of the user request (ID:text):'
                    jq -r 'map("\(.id):\(.text)") | range(0; length; 12) as $i | .[$i:$i+12] | join(" ")' source-words.json
                fi
                exit 0
            fi
            echo 'For aggregates or other grouped outputs, use the full goal form below instead. Return only one response.'
        fi
        cat "$here/interpret-goal.txt"
        jq -c '.format_hints as $h | {formats:.group_report.inputs, readers:[.group_report.sources[] |
            select(.input as $f | $h|index($f)!=null)]}' vocabulary.json
        exit 0
    fi
    cat "$here/interpret-report.txt"
    if jq -e '.group_report.first' vocabulary.json >/dev/null; then
        echo 'Return a report for each output. If a requested behavior requires a different kind of program, return exactly {"general":true}. For an unresolved user choice return {"clarify":"specific question"}.'
        jq -c '{formats:.group_report.inputs,outcomes}' vocabulary.json
        exit 0
    fi
    cat <<'ACTIONS'
For other results, use {"operations":[{"outcome":"listed outcome ID","parameters":{}}],"runtime":[],"uncovered":[]} as the requirement. Preserve explicitly requested transformations and their order. Bind the listed parameters. Columns start at zero and source rows at one. Reading and writing are implicit unless a specific decoding step is requested. If a necessary user choice is ambiguous, return {"clarify":"specific question"}.
ACTIONS
elif [[ $profile == single ]]; then cat "$here/interpret-provider.txt"; else cat "$here/interpret-sequence.txt"; fi
cat <<'FIELDS'
For content, use "whole" when the output is the complete transformed result. Use "text", "pages", "embedded_images", "metadata", "audio" or "video" for extracting that part of a source document, and "other" for an unlisted part. The output MIME type describes the result's encoding.
Include an operation for a requested change or independently requested outcome. Ordinary reading and writing are implicit. Use the role's text to describe the affected collection, what changes, and what must be preserved.
FIELDS
echo 'In a requirement, runtime is an array of applicable guarantee IDs, for example ["arguments"], or [] when none apply. The descriptions below explain each ID.'
jq -c '{runtime_guarantees:to_entries|map({id:.key,description:.value})}' "$here/cli-guarantees.json"
jq -c '{formats,outcomes}' vocabulary.json
if jq -e 'any(.outcomes[].parameters[]; type=="object" and has("format"))' vocabulary.json >/dev/null; then
    echo 'For requirements using operations, check the output fields and ordering guarantees after each requested operation. Keep every remaining obligation in uncovered.'
fi
# Present literal media identifiers separately from catalog examples. The interpreter still assigns their roles.
explicit=$(jq -Rrs '[scan("\\b(?:application|audio|font|image|message|model|multipart|text|video)/[A-Za-z0-9.+_-]*[A-Za-z0-9_-]")]|unique|join(" ")' request.txt)
if [[ -n $explicit ]]; then
    printf 'Media types explicitly named in this request: %s. Assign each to the file it describes. Preserve its exact subtype even when it is absent from the catalog.\n' "$explicit"
fi
if [[ $profile != single && -f $bundle/providers/library.json ]]; then
    cat "$here/header-instructions.txt"
    jq -c '([.classes[].methods]|add) as $methods |
            {type:"object",required:["kind","filename","class_name","value_type","methods","uncovered"],
             properties:{kind:{const:"header"},filename:{type:"string"},class_name:{type:"string"},
             value_type:{enum:(.value_types|keys)},methods:{type:"object",additionalProperties:{enum:(($methods|keys)+["unknown"])}},
             uncovered:{type:"array",items:{type:"string"}}},operations:($methods|map_values(.meaning))}' "$bundle/providers/library.json"
fi
