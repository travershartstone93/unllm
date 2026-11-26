#!/bin/bash
# Exercise candidate enumeration and abstention without a corpus or model.
set -euo pipefail
integrated=$(cd "$(dirname "$0")" && pwd)
source "$integrated/verify-populations.sh"
here="$PWD/population-tools"
mkdir "$here"
cat > "$here/assemble.sh" <<'TOOL'
#!/bin/bash
echo 0 > assembly-gaps.json
TOOL
chmod +x "$here/assemble.sh"
gaps=0 b19=unused spec=spec.json
status() { :; }
build_program() {
    mkdir -p project
    jq -c '[.r.goal.predicates[].population]' requirements.json > project/converter
}
verify() {
    local candidate=${2:-project/converter}
    jq --arg mode "$mode" '{checks:{fixture:{exit:0,pass_:
      ($mode=="weak" or ($mode=="distinct" and .==["winner","winner","candidates"]))}}}' "$candidate" > "$1-checks.json"
}
passes() { jq -e 'all(.checks[];.pass_)' "$1" >/dev/null; }
publish_reassembly() { cp "$1/project/converter" project/converter; }
assess_candidate() { passes "$1-checks.json" && exit 0; exit 1; }

for mode in distinct weak impossible; do
    mkdir -p "$mode/components"
    (
        cd "$mode"
        run=$PWD
        echo '{"roles":[{"id":"r"}]}' > "$spec"
        echo '{}' > components/input-route.json
        echo '[]' > components/picker-helpers.json
        echo '{"providers":[]}' > components/emission.json
        touch request.txt
        jq -n 'def p($f;$who): {field:$f,population:$who,literal:1,comparison:"eq",
          if_best_fails:(if $who=="winner" then "omit_group" else "use_alternative" end)};
          {r:{goal:{predicates:[p("a";"candidates"),p("a";"candidates"),p("b";"winner")]}}}' > requirements.json
        verify_populations
    ) && code=0 || code=$?
    jq -e '.tested==4' "$mode/population-checks/decision.json" >/dev/null
    case "$mode" in
        distinct) [[ $code == 0 ]]; jq -e '.passing_masks==[3]' "$mode/population-checks/decision.json" >/dev/null ;;
        weak) [[ $code == 2 ]]; jq -e '.completed_at=="clarify"' "$mode/result.json" >/dev/null ;;
        impossible) [[ $code == 2 ]]; jq -e '.completed_at=="requires_verification" and .checks_passed==false' "$mode/result.json" >/dev/null ;;
    esac
done
