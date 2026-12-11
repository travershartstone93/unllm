#!/usr/bin/env bash
# Match a preflight's immutable semantics to a real ordinary parent program.
set -euo pipefail
self=$(realpath "$0")
source "$(dirname "$self")/terminal_consumer.sh"

resolve_exact() {
  local dir=$1 spec=$2 rc=0
  mkdir "$dir"
  timeout 30 bwrap --unshare-net --die-with-parent --ro-bind / / --dev-bind /dev /dev --proc /proc --tmpfs /tmp \
    --bind "$dir" "$dir" --chdir "$dir" --clearenv --setenv PATH /usr/bin --setenv LANG C.UTF-8 \
    --setenv UNLLM_MODEL off --setenv UNLLM_NO_SERVER 1 -- "$worker_bin" resolve "$parent" "$parent_pin" "$spec" \
    >"$dir/decision.json" 2>"$dir/stderr" || rc=$?
  if [[ $rc == 0 ]]; then
    jq -e --arg pin "$parent_pin" 'select(.catalog_sha256==$pin and .search_complete==true and .development_only==false)' \
      "$dir/decision.json" > "$dir/result.json"
  else
    jq -n --argjson code "$rc" --rawfile diagnostic "$dir/stderr" '
      {status:(if ($diagnostic|test("Unsupported.*domain|Unsupported type|Invalid standard program identity";"i"))
               then "unsupported_transport" else "planner_error" end),exit:$code,diagnostic:$diagnostic}
    ' > "$dir/result.json"
  fi
}

boxed_program() {
  local dir=$1 plan=$2 goal=$3 path build decision pin
  [[ $(cat "$dir/cli.exit") == 0 ]]
  path=$(jq -er .program "$dir/cli.json")
  [[ -x "$path" && "$path" == "$dir/"* && $(realpath "$path") == "$path" ]]
  pin=$(sha "$path")
  build=$(dirname "$path")
  decision="$build/decision.json"
  jq -e --arg catalog "$parent_pin" --arg pin "$pin" --arg goal "$(sha "$goal")" '
    .schema=="unllm.installed-file-build/1" and .catalog_sha256==$catalog and .exit==0
      and .program_sha256==$pin and .specification_sha256==$goal and .arguments==["INPUT","OUTPUT"]
  ' "$dir/cli.json" >/dev/null
  jq -e --arg catalog "$parent_pin" --slurpfile plan "$plan" '
    .schema=="unllm.boxed-formula-decision/1" and .catalog_sha256==$catalog and .status=="selected"
      and .development_only==false and .selected.qualified==$plan[0].binding
      and .selected.descriptor==$plan[0].descriptor
  ' "$decision" >/dev/null
  jq -e --slurpfile plan "$plan" '
    .providers|length==1 and .[0].status=="complete"
      and (.[0].plan.steps|map(.provider))==[$plan[0].binding.key.binding_id]
  ' "$build/emission.json" >/dev/null
  jq -n --arg program "$path" --arg exe "$pin" --arg closure "$output/boxed-runtime-pins.tsv" \
     --arg closure_pin "$(sha "$output/boxed-runtime-pins.tsv")" \
     --arg decision "$decision" --arg decision_pin "$(sha "$decision")" --arg emitter "$(sha "$build/emission.json")" \
     '{path:$program,sha256:$exe,argv:["INPUT","OUTPUT"],runtime_closure:{path:$closure,sha256:$closure_pin},
       decision:{path:$decision,sha256:$decision_pin},emission_sha256:$emitter}' > "$dir/app.json"
}

boxed_closure() {
  local file digest index="$output/boxed-runtime-pins.tsv"
  jq -er '.files|to_entries[]|select(.key|startswith("bundle/runtime/boxed-formulas/"))|[.key,.value]|@tsv' \
    "$parent/manifest.json" > "$index"
  while IFS=$'\t' read -r file digest; do
    check_pin "$parent/$file" "$digest"
    [[ $(realpath "$parent/$file") == "$parent/$file" ]] || die "Redirected boxed runtime file"
  done < "$index"
  [[ $(find "$parent/bundle/runtime/boxed-formulas" -mindepth 1 ! -type d -printf x|wc -c) == "$(wc -l < "$index")" ]] ||
    die "Missing or extra boxed runtime members"
}

invoke_boxed() {
  local program=$1 input=$2 dir=$3 rc=0
  timeout 30 bwrap --unshare-all --new-session --die-with-parent --ro-bind /usr /usr --dev /dev --proc /proc \
    --symlink usr/lib /lib --symlink usr/lib /lib64 --tmpfs /tmp --dir /opt \
    --ro-bind "$parent/bundle/runtime/boxed-formulas" /opt/brick-boxed --ro-bind "$program" /program \
    --ro-bind "$input" /input.json --bind "$dir" /result --chdir /result --clearenv \
    --setenv PATH /usr/bin --setenv HOME /tmp --setenv GSETTINGS_BACKEND memory --setenv LANG C.UTF-8 -- \
    /usr/bin/prlimit --cpu=12:12 --as=1073741824:1073741824 --core=0 --fsize=1048576:1048576 -- \
    /program /input.json /result/actual > "$dir/stdout" 2> "$dir/stderr" || rc=$?
  printf '%s\n' "$rc" > "$dir/exit"
}

retained_standard() {
  local plan=$1 dir=$2 row build id program sha runtime audit selected name digest
  id=$(jq -er .binding.logical_id "$plan")
  row=$(jq -ce --arg id "$id" 'first(.[]|select(.logical_id==$id and .outcome.state=="passed"))' "$output/prior-standard-ledger.json")
  build=$(jq -er .retained_build <<< "$row")
  program="$build/program"
  sha=$(jq -er .program_sha256 <<< "$row")
  check_pin "$program" "$sha"
  runtime="$build/runtime-link.json"
  audit="$(jq -er .current_observation <<< "$row")/runtime.json"
  selected="$(dirname "$build")/selected.json"
  check_pin "$runtime" "$(jq -er .runtime_link_sha256 "$audit")"
  check_pin "$selected" "$(jq -er .selected_sha256 "$audit")"
  jq -e --arg parent "$parent_pin" --slurpfile plan "$plan" '
    .catalog_sha256==$parent and .status=="selected" and .selected.qualified==$plan[0].binding
      and .selected.descriptor==$plan[0].descriptor
  ' "$selected" >/dev/null
  jq -e --arg parent "$parent_pin" --arg exe "$sha" --slurpfile plan "$plan" '
    .catalog_sha256==$parent and .program_sha256==$exe and .runtime==$plan[0].descriptor.runtime
  ' "$runtime" >/dev/null
  while IFS=$'\t' read -r name digest; do
    [[ "$name" =~ ^[A-Za-z0-9][A-Za-z0-9_.+-]{0,127}$ && "$name" != *..* ]]
    check_pin "$build/runtime/$name" "$digest"
  done < <(jq -er '.runtime.files|to_entries[]|[.key,.value]|@tsv' "$runtime")
  jq -n --arg app "$program" --arg sha "$sha" --arg runtime "$runtime" --arg runtime_pin "$(sha "$runtime")" \
    --arg decision "$selected" --arg decision_pin "$(sha "$selected")" '
    {path:$app,sha256:$sha,argv:["INPUT","OUTPUT"],materialization:"verified_retained_parent",
     decision:{path:$decision,sha256:$decision_pin},runtime:{path:$runtime,sha256:$runtime_pin}}
  ' > "$dir/app.json"
}

pair_worker() {
  local path=$1 dir=$2 plan="$1/plan.json" spec="$1/goal.json" program id wire
  mkdir "$dir"
  wire=$(jq -er .rule.wire "$plan")
  corpus "$dir/installed/corpus" "$parent" "$parent_pin"
  build parent "$spec" "$dir/installed"
  if [[ "$wire" == boxed ]]; then
    boxed_program "$dir/installed" "$plan" "$spec"
  elif [[ $(cat "$dir/installed/cli.exit") == 153 ]]; then
    retained_standard "$plan" "$dir/installed"
  else
    checked_application "$dir/installed" "$plan" "$spec"
    cp "$dir/installed/verified-build.json" "$dir/installed/app.json"
  fi
  program=$(jq -er .path "$dir/installed/app.json")
  id=$(jq -er .binding.logical_id "$plan")
  remove_binding "$id" "$spec" "$dir/removed"
  mkdir "$dir/valid" "$dir/invalid"
  printf '%s\n' 'retained destination' > "$dir/invalid/prior"
  cp "$dir/invalid/prior" "$dir/invalid/actual"
  if [[ "$wire" == boxed ]]; then
    invoke_boxed "$program" "$path/input.json" "$dir/valid"
    invoke_boxed "$program" "$path/invalid.json" "$dir/invalid"
  else
    invoke "$program" "$path/input.json" "$dir/valid" null
    invoke "$program" "$path/invalid.json" "$dir/invalid" null
  fi
  [[ $(cat "$dir/valid/exit") == 0 && $(cat "$dir/invalid/exit") == 1 ]]
  cmp -s "$dir/invalid/prior" "$dir/invalid/actual"
  "$oracle" score "$path" "$dir/valid/actual" "$dir/score.json"
  jq --slurpfile score "$dir/score.json" --slurpfile app "$dir/installed/app.json" \
    --slurpfile removal "$dir/removed/result.json" '
    . + {outcome:$score[0].diagnostic,score:$score[0],program:$app[0],removal:$removal[0],
      ordinary_program_invocations:2,invalid_output_preserved:true}
  ' "$plan" > "$dir/result.json"
}

batch() {
  [[ $# == 4 ]] || die "Usage: ordinary_parent_overlap.sh POLICY POLICY_SHA FIRST_FREEZE_SEAL NEW_WORKDIR"
  local policy=$1 pin=$2 seal work plans started job pair rc
  policy=$(realpath "$policy")
  seal=$(realpath "$3")
  work=$(dirname "$seal")
  [[ $(dirname "$policy") == "$work" ]] || die "Use the policy from the sealed plan root"
  output=$(realpath -m "$4")
  check_pin "$policy" "$pin"
  (cd "$work" && sha256sum --quiet --strict -c "$seal")
  plans="$work/first-freeze"
  mkdir "$output"
  mkdir "$output/exact" "$output/pairs" "$output/bundles"
  started=$(date +%s%3N)
  cli=$(tool "$policy" installed_cli)
  compiler=$(tool "$policy" compiler)
  worker_bin=$(tool "$policy" installed_worker)
  oracle=$(tool "$policy" oracle)
  IFS=$'\t' read -r parent parent_pin < <(jq -er '.parent|[.path,.sha256]|@tsv' "$policy")
  check_pin "$parent/manifest.json" "$parent_pin"
  [[ $(jq -cS .parent "$plans/plan.json") == "$(jq -cS .parent "$policy")" ]] || die "Crossed parent scope"
  local prior prior_pin prior_ledger prior_ledger_pin prior_seal prior_seal_pin
  IFS=$'\t' read -r prior prior_pin < <(jq -er '.prior_standard_use|[.path,.sha256]|@tsv' "$policy")
  check_pin "$prior" "$prior_pin"
  IFS=$'\t' read -r prior_ledger prior_ledger_pin < <(jq -er '.ledger|[.path,.sha256]|@tsv' "$prior")
  check_pin "$prior_ledger" "$prior_ledger_pin"
  IFS=$'\t' read -r prior_seal prior_seal_pin < <(jq -er '.evidence_seal|[.path,.sha256]|@tsv' "$prior")
  check_pin "$prior_seal" "$prior_seal_pin"
  (cd "$(dirname "$prior_seal")" && sha256sum --quiet --strict -c "$(basename "$prior_seal")")
  cp "$prior_ledger" "$output/prior-standard-ledger.json"
  boxed_closure
  stage=$parent
  stage_pin=$parent_pin
  cp -a --reflink=auto "$parent/bundle" "$output/bundles/parent"
  check_pin "$output/bundles/parent/SHA256SUMS" "$(jq -er .bundle_sha256 "$parent/manifest.json")"
  (cd "$output/bundles/parent" && sha256sum --quiet --strict -c SHA256SUMS)
  ln -s parent "$output/bundles/stage"
  while IFS= read -r job; do
    [[ "$job" =~ ^family-bulk-[a-f0-9]{24}$ ]]
    resolve_exact "$output/exact/$job" "$plans/exact/$job.json"
  done < <(jq -er '.jobs[].id' "$plans/plan.json")
  while IFS= read -r pair; do
    [[ "$pair" =~ ^pairs/family-bulk-[a-f0-9]{24}-[A-Za-z0-9_]+$ ]]
    rc=0
    "$self" --compare "$parent" "$parent_pin" "$output" "$cli" "$compiler" "$oracle" "$plans/$pair" "$output/$pair" \
      >"$output/$pair.stdout" 2>"$output/$pair.stderr" || rc=$?
    if [[ "$rc" != 0 ]]; then
      jq --argjson code "$rc" --arg reason "$output/$pair.stderr" '
        . + {outcome:"unknown",consumer_failure:$code,diagnostic_log:$reason,ordinary_program_invocations:0}
      ' "$plans/$pair/plan.json" > "$output/$pair/result.json"
    fi
  done < <(jq -er '.jobs[].comparisons[]' "$plans/plan.json")
  (
    cd "$work"
    sha256sum --quiet --strict -c "$seal"
  )
  jq -n --slurpfile plan "$plans/plan.json" --arg out "$output" '
    $plan[0].jobs | map(. + {exact_decision:($out+"/exact/"+.id+"/result.json"),
       parent_observations:(.comparisons|map($out+"/"+.+"/result.json"))})
  ' > "$output/ledger-index.json"
  date +%s%3N > "$output/finished.ms"
  printf '%s\n' "$(( $(cat "$output/finished.ms") - started ))" > "$output/wall-ms"
}

if [[ ${1:-} == --compare ]]; then
  shift
  [[ $# == 8 ]] || die "Expected internal operands"
  parent=$1 parent_pin=$2 output=$3 cli=$4 compiler=$5 oracle=$6 stage=$1 stage_pin=$2
  pair_worker "$7" "$8"
else
  batch "$@"
fi
