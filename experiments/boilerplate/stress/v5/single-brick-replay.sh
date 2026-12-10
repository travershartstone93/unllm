#!/bin/bash
set -euo pipefail
export LC_ALL=C
export PATH=/usr/bin
export UNLLM_MODEL=off UNLLM_NO_SERVER=1
unset UNLLM_FILE_BUILD_RESOURCES

[[ $# == 7 ]] || {
  printf '%s\n' 'Usage: single-brick-replay.sh VERIFIER SHA POLICY SHA AUTHENTICATED_RETURN SHA NEW_OUTPUT' >&2
  exit 2
}
verifier=$1 verifier_pin=$2 policy=$3 policy_pin=$4 returned=$5 returned_pin=$6 work=$7
sha() { sha256sum < "$1" | cut -d' ' -f1; }
check_pin() { [[ "$2" =~ ^[0-9a-f]{64}$ && $(sha "$1") == "$2" ]]; }
ref() { jq -er "$1 | [.path,.sha256] | @tsv" "$policy"; }
check_pin "$verifier" "$verifier_pin"
check_pin "$policy" "$policy_pin"
check_pin "$returned" "$returned_pin"
read -r builder builder_pin < <(ref .builder)
check_pin "$builder" "$builder_pin"
work=$(realpath -m "$work")
"$verifier" single-brick "$policy" "$policy_pin" "$returned" "$returned_pin" "$work"
selection="$work/selection.json"
read -r package package_pin < <(jq -er '.catalog | [.path,.sha256] | @tsv' "$selection")

case $(jq -er .mode "$selection") in
  historical)
    read -r removal removal_pin < <(ref .removal)
    read -r member_policy member_policy_pin < <(ref .member_policy)
    check_pin "$removal" "$removal_pin"
    [[ $(dirname "$(realpath "$removal")")/batch-policy.sh == "$member_policy" ]]
    check_pin "$member_policy" "$member_policy_pin"
    binding=$(jq -er .binding.logical_id "$selection")
    program="$work/stage/build/program"
    check_pin "$program" "$(jq -er .stage_build.program_sha256 "$selection")"
    "$removal" "$builder" "$package" "$package_pin" "$work/stage/goal.json" "$binding" "$work/removal"
    ;;
  campaign)
    read -r member_replay member_replay_pin < <(ref .member_replay)
    read -r preflight preflight_pin < <(ref .enrollment)
    check_pin "$member_replay" "$member_replay_pin"
    check_pin "$preflight" "$preflight_pin"
    companion_dir=$(dirname "$(realpath "$member_replay")")
    for entry in 'removal exact-removal.sh' 'member_policy batch-policy.sh' 'scorer score-results'; do
      read -r field name <<< "$entry"
      read -r path pin < <(ref ".$field")
      [[ "$path" == "$companion_dir/$name" ]]
      check_pin "$path" "$pin"
    done
    read -r parent parent_pin < <(jq -er '.parent | [.path,.sha256] | @tsv' "$selection")
    "$member_replay" "$builder" "$builder_pin" "$package" "$package_pin" "$returned" "$returned_pin" \
      "$work" "$preflight" "$parent" "$parent_pin"
    jq -e '.status=="delivered" and .passed_rows>0 and .removed and .producer_selected' "$work/receipt.json" >/dev/null
    program="$work/build/program"
    check_pin "$program" "$(jq -er .program_sha256 "$work/build/runtime-link.json")"
    ;;
esac
jq -n --arg selection "$(sha "$selection")" --arg path "$program" --arg program "$(sha "$program")" \
  --arg removal "$(sha "$work/removal/receipt.json")" \
  '{schema:"unllm.single-brick-delivery/1",selection_sha256:$selection,program:{path:$path,sha256:$program},argv:["INPUT","OUTPUT"],exact_removal_sha256:$removal}' \
  > "$work/delivery.json"
