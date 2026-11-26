#!/bin/bash
# Invoke a hosted model for one pipeline stage. Keep every provider attempt in order.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
source "$here/report-options.sh"
call=$(realpath -e "${1:?Supply the stage call directory}")
recovery=${2:-$call/service-recovery}
service_state=${XDG_STATE_HOME:-$HOME/.local/state}/opencode
command -v opencode >/dev/null
mkdir -p "$call/empty" "$call/attempts"
cd "$call/empty"
prompt=$(<"$call/prompt.txt")
word_request=/dev/null
if [[ ${call##*/} == interpret && $BRICK_SOURCE_WORDS == 1 &&
      -f $call/../../source-words.json ]] &&
   jq -e '.group_report.source_words' "$call/../../vocabulary.json" >/dev/null; then
    word_request="$call/../../request.txt"
fi
models=(opencode/big-pickle opencode/iceman-free)
quota_limited=false
attempt_count=0
for ((index=0; index<${#models[@]}; )); do
    model=${models[index]}
    attempt_count=$((attempt_count + 1))
    attempt="attempts/$attempt_count"
    mkdir "$call/$attempt"
    printf '%s\n' "$model" > "$call/$attempt/model.txt"
    for file in model.txt events.jsonl stderr.txt; do
        ln -sfn "$attempt/$file" "$call/$file"
    done
    rc=0
    if [[ $model == opencode/* ]]; then
        # A restart takes the exclusive lock on this same stable directory.
        gate=()
        if [[ -d $service_state ]] && command -v flock >/dev/null; then
            gate=(flock --shared --close "$service_state")
        fi
        previous_pid=$(jq -er '.pid | numbers' "$service_state/service.json" 2>/dev/null) || previous_pid=
        OPENCODE_CONFIG_CONTENT='{"permission":{"*":"deny"}}' "${gate[@]}" timeout 480 opencode run \
            --model "$model" --format json "$prompt" > "$call/events.jsonl" 2> "$call/stderr.txt" || rc=$?
    else
        bash "$here/anonymous-call.sh" "$model" "$call" "$call/$attempt" \
            > "$call/events.jsonl" 2> "$call/stderr.txt" || rc=$?
    fi
    printf '%s\n' "$rc" > "$call/$attempt/exit-code.txt"

    if jq -es 'any(.[]; (.type // "") | startswith("tool"))' "$call/events.jsonl" >/dev/null 2>&1; then
        echo "Unexpected OpenCode tool action from $model" >&2
        exit 1
    fi
    if (( rc == 0 )) && jq -es -L "$here" --rawfile source "$word_request" --arg model "$model" --arg stage "${call##*/}" --arg grounded "$BRICK_GROUNDED_REPORT" '
        include "interpret-shape";
        select(all(.[]; .type != "error")) | [.[] | select(.type=="text") | .part.text] | join("") |
        sub("^\\s*```(json)?\\s*";"") | sub("\\s*```\\s*$";"") |
        (if $grounded=="1" and $stage=="interpret" then sub("(?<=})\\.\\s*$";"") else . end) | fromjson | select(type=="object") |
        select(if ($model|startswith("opencode/")) then true
          elif $stage=="interpret" then
            (.clarify|type=="string" and length>0) or .=={"general":true} or valid_cli_roles or
            ($grounded=="1" and ([indexed_tests($source) | report_envelope]|length)==1) or
            (.artifact.kind=="header" and (.artifact.filename|type=="string") and
             (.artifact.methods|type=="object") and (.responsibilities|type=="array" and length>0))
          elif $stage=="edit" then (.edits|type=="array") and (.add_packages|type=="array")
          elif $stage=="responsibilities" then (.responsibilities|type=="array")
          else true end)
    ' "$call/events.jsonl" > "$call/$attempt/response.json" 2>> "$call/stderr.txt"; then
        ln -s "$attempt/response.json" "$call/response.json"
        exit 0
    fi

    if [[ $model == opencode/* ]] && jq -es 'any(.[]; .type=="error" and
        ((.error.status // .error.data.statusCode | tostring)=="429" or .error.type=="provider.quota"))' \
        "$call/events.jsonl" >/dev/null 2>&1; then
        quota_limited=true
        if mkdir -- "$recovery" 2>/dev/null; then
            printf '%s\n' "$call/$attempt" > "$recovery/trigger.txt"
            if [[ -d $service_state ]] && flock --exclusive --nonblock --conflict-exit-code 75 --close "$service_state" \
                bash "$here/opencode-restart.sh" "$service_state" "$previous_pid" > "$recovery/restart.log" 2>&1; then
                echo retry_same_model > "$recovery/result.txt"
                continue
            elif (( $? == 75 )); then
                echo "Another pipeline call holds the service lock." > "$recovery/restart.log"
            fi
            echo continue_fallback > "$recovery/result.txt"
        fi
    fi
    if (( index == 1 )); then
        # Ask for the list only after both preferred models have failed.
        if timeout 30 opencode models > "$call/available-models.txt" 2> "$call/model-list.stderr.txt"; then
            mapfile -t others < <(awk '/^opencode\/[A-Za-z0-9._-]+-free$/ && $0 != "opencode/iceman-free" && !seen[$0]++' "$call/available-models.txt")
            models+=("${others[@]}")
        fi
    fi
    if [[ $model == opencode/* && $quota_limited == true ]] && (( index + 1 == ${#models[@]} )); then
        models+=(ovhcloud/gpt-oss-120b aihorde/Qwen/Qwen3.8-Flash-Next)
    fi
    index=$((index + 1))
done
echo "No usable response from $attempt_count hosted model attempts. See $call/attempts." >&2
exit 1
