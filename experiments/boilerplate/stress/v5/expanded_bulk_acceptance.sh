#!/usr/bin/env bash
set -euo pipefail
here=$(dirname "$(realpath "$0")")
sha() { sha256sum < "$1" | cut -d' ' -f1; }
die() { printf '%s\n' "$*" >&2; exit 2; }
pin() {
  [[ "$2" =~ ^[0-9a-f]{64}$ && -f "$1" && $(sha "$1") == "$2" ]] ||
    die "Missing or crossed pin: $1"
}
pin_field() {
  local document=$1 field=$2 path digest
  read -r path digest < <(jq -er --arg field "$field" '.[$field]|[.path,.sha256]|@tsv' "$document")
  pin "$path" "$digest"
  printf '%s\n' "$path"
}

join() {
  local completion=$1 policy=$2 output=$3 root producer seal stage parent manifest qp standard verified old
  seal=$(pin_field "$completion" seal)
  root=$(dirname "$seal")
  (cd "$root" && sha256sum --quiet --strict -c "$(basename "$seal")")
  producer=$(pin_field "$completion" producer)
  for side in catalog parent; do
    read -r directory digest < <(jq -er --arg side "$side" '.[$side]|[.path,.sha256]|@tsv' "$producer")
    pin "$directory/manifest.json" "$digest"
  done
  stage=$(jq -er .catalog.path "$producer")
  parent=$(jq -er .parent.path "$producer")
  manifest="$stage/manifest.json"
  qp="$stage/qualified-bindings.json"
  standard="$stage/standard-programs.json"
  pin "$qp" "$(jq -er '.files["qualified-bindings.json"]' "$manifest")"
  pin "$standard" "$(jq -er '.files["standard-programs.json"]' "$manifest")"
  old=$(pin_field "$policy" prior_supplement)
  verified="$root/comparison/verified-executions.json"
  jq -nce --slurpfile completion "$completion" --slurpfile rows "$root/comparison/member-ledger.json" \
    --slurpfile verified "$verified" --slurpfile qp "$qp" --slurpfile descriptors "$standard" \
    --slurpfile transfers "$old" --arg producer "$producer" --arg stage "$stage" \
    --arg stage_sha "$(sha "$manifest")" --arg parent "$parent" --arg parent_sha "$(sha "$parent/manifest.json")" \
    --arg retained "$(jq -er .retained_program_root "$policy")" '
    def check($ok;$why): if $ok then . else error($why) end;
    . as $start |
    ($rows[0]) as $rows | ($verified[0]) as $verified |
    check(($rows|length)==($verified|length) and ($rows|map(.job)|sort)==($verified|map(.id)|sort)
          and ($rows|map(.job)|unique|length)==($rows|length);"Completion and audited execution membership differ") |
    ($verified|INDEX(.id)) as $checks | ($qp[0].records|INDEX(.binding.logical_id)) as $qualified |
    ($descriptors[0].bindings|INDEX(.logical_id)) as $descriptors |
    {schema:"unllm.expanded-bulk-baseline/1",stage:{path:$stage,sha256:$stage_sha},parent:{path:$parent,sha256:$parent_sha},
     producer_return:$completion[0].producer,retained_program_root:$retained,
     jobs:[$rows[] | . as $row | $checks[.job] as $check |
      check(.status == $check.status;"Disposition differs for " + .job) |
      .descriptor=$descriptors[.logical_id//""] | .qualification=$qualified[.logical_id//""] |
      if .status=="delivered" then
        check(.program_sha256==$check.program_sha256 and .logical_id==$check.logical_id and .removed
          and .descriptor.binding_sha256==.qualification.binding.binding_sha256
          and .descriptor.contract_sha256==.qualification.binding.contract_sha256
          and .descriptor.logical_id==.logical_id;"Missing or crossed delivered member " + .job) |
        .existing_supplement=.supplemental.reference |
        if .supplemental.executed_rows==0 and .supplemental.frozen_rows==0 then
          .baseline_category="eligible_expansion"
        elif .supplemental.executed_rows>0 and (.supplemental.frozen_rows==.supplemental.executed_rows) then
          check(($transfers[0].jobs[.job].cases|length)>0;"Supplement is outside the pinned case inventory") |
          .baseline_category="already_supplemented"
        else error("Unexpected partial prior supplemental disposition for "+.job) end
      else .baseline_category="not_delivered" end
      ]} |
    check(([.jobs[]|select(.status=="delivered")|.logical_id]|unique|length)==([.jobs[]|select(.status=="delivered")]|length);
          "Repeated logical executable IDs in the completed ledger")
  ' > "$output"
  # The producer stage may include inherited entries. The delivered ledger must
  # refer to a terminal member of this exact producer return in every case.
  jq --stream -nc '[inputs | select(length==2 and (.[0]|length)==4 and .[0][0]=="members" and .[0][2]=="binding" and .[0][3]=="logical_id")|.[1]]' "$producer" > "$output.members.tmp"
  jq -e --slurpfile ids "$output.members.tmp" '
    ($ids[0]|map({key:.,value:true})|from_entries) as $known |
    all(.jobs[]|select(.status=="delivered"); $known[.logical_id]==true)
  ' "$output" >/dev/null || die "A delivered member is outside the producer return"
  rm "$output.members.tmp"
}

verify_evidence() {
  local baseline=$1 stage manifest file digest inventory
  stage=$(jq -er .stage.path "$baseline")
  manifest="$stage/manifest.json"
  inventory=$(jq -nr --slurpfile base "$baseline" --slurpfile manifest "$manifest" '
    $base[0].jobs[]|select(.baseline_category=="eligible_expansion")|.logical_id as $id |
    ["scope.json","standalone.json","contract.json","manifest.json"][] |
    ("evidence/retained-bindings/" + $id + "/" + .) as $path |
    [$path,$manifest[0].files[$path]] | @tsv')
  [[ -n "$inventory" ]] || return 0
  while IFS=$'\t' read -r file digest; do
    pin "$stage/$file" "$digest"
  done <<< "$inventory"
}

freeze() {
  local policy=$1 policy_sha=$2 engine=$3 engine_sha=$4 out=$5 completion pg own duck lisp novelty
  local -a prior=()
  pin "$policy" "$policy_sha"
  jq -e '.schema=="unllm.expanded-bulk-acceptance-policy/1"
    and .max_generated_rows_per_member==12' "$policy" >/dev/null || die "Unsupported reference policy"
  pin "$engine" "$engine_sha"
  completion=$(pin_field "$policy" completion)
  pg=$(pin_field "$policy" pg_ledger)
  own=$(pin_field "$policy" pg_original)
  duck=$(pin_field "$policy" duck_source)
  lisp=$(pin_field "$policy" lisp_reference)
  novelty=$(pin_field "$policy" novelty)
  if jq -e 'has("refine_first_plan")' "$policy" >/dev/null; then
    prior=("$(pin_field "$policy" refine_first_plan)")
  fi
  mkdir "$out"
  join "$completion" "$policy" "$out/baseline.json"
  verify_evidence "$out/baseline.json"
  "$engine" freeze "$out/baseline.json" "$pg" "$own" "$duck" "$lisp" "$novelty" "$out/frozen" "${prior[@]}"
  cp "$policy" "$out/policy.json"
  printf '%s\n' "$engine_sha" > "$out/engine.sha256"
  (cd "$out" && {
    sha256sum baseline.json policy.json engine.sha256
    find frozen -type f -print0 | sort -z | xargs -0 sha256sum
  } > FREEZE.sha256)
}

invoke() {
  local build=$1 input=$2 dest=$3
  timeout 24 bwrap --unshare-all --clearenv --new-session --die-with-parent --ro-bind /usr /usr \
    --symlink usr/lib /lib --symlink usr/lib /lib64 --proc /proc --dev /dev --tmpfs /tmp \
    --ro-bind "$build" /app --ro-bind "$input" /input.json --bind "$dest" /result --chdir /result -- \
    /usr/bin/prlimit --cpu=12:12 --core=0 --as=1073741824:1073741824 --fsize=1048576:1048576 -- \
    /app/program /input.json /result/output.json > "$dest/stdout" 2> "$dest/stderr"
}

verify_build() (
  set -euo pipefail
  local member=$1 catalog=$2 jobdir=$3 out=$4 parent=$5 digest file runtime original_files goal
  local -a keys files
  runtime="$jobdir/build/runtime-link.json"
  goal=$(jq -cjS . "$jobdir/goal.json" | sha256sum | cut -d' ' -f1)
  jq -e --arg catalog "$catalog" --slurpfile member "$member" '
    $member[0].member as $m |
    .schema=="unllm.standard-program-link/1" and .abi=="unllm_standard_file_1"
      and .catalog_sha256==$catalog and .program_sha256==$m.program_sha256
      and .binding==$m.qualification.binding.key.binding_id and .runtime==$m.descriptor.runtime
  ' "$runtime" >/dev/null || die "Crossed runtime manifest"
  jq -e --arg catalog "$catalog" --arg goal "$goal" --slurpfile member "$member" '
    $member[0].member as $m |
    .catalog_sha256==$catalog and .goal_sha256==$goal
      and .selected.descriptor==$m.descriptor and .selected.qualified==$m.qualification.binding
  ' "$jobdir/selected.json" >/dev/null || die "Crossed original qualified selection"
  jq -e --arg parent "$parent" --arg goal "$goal" '
    .catalog_sha256==$parent and .goal_sha256==$goal and .search_complete==true
      and .status=="no_qualified_provider" and .selected==null
  ' "$jobdir/parent.json" >/dev/null || die "Crossed archived parent decision"
  jq -e --slurpfile member "$member" '
    .logical_id==$member[0].member.logical_id and .refused_before_compile==true
      and (.scratch_manifest_sha256|test("^[0-9a-f]{64}$"))
  ' "$jobdir/removal/receipt.json" >/dev/null || die "Missing matching exact-removal receipt"
  original_files=$(jq -er .member.original_frozen_files "$member")
  for ((i=0; i<original_files; ++i)); do
    for file in "case-$i/input.json" "case-$i/output.json"; do
      [[ ! -f "$jobdir/$file" ]] || printf '%s  %s\n' "$(sha "$jobdir/$file")" "$file"
    done
  done > "$out/original-file-digests.txt"
  pin "$jobdir/goal.json" "$(jq -er .member.goal_sha256 "$member")"
  pin "$jobdir/build/program" "$(jq -er .member.program_sha256 "$member")"
  [[ -x "$jobdir/build/program" ]] || die "Retained program is not executable; use the original ordinary build pin"
  while IFS=$'\t' read -r file digest; do
    [[ "$file" =~ ^[A-Za-z0-9_.+-]+$ && "$file" != . && "$file" != .. ]] || die "Unsafe runtime name"
    pin "$jobdir/build/runtime/$file" "$digest"
  done < <(jq -er '.runtime.files|to_entries[]|[.key,.value]|@tsv' "$runtime")
  readarray -t keys < <(jq -er '.runtime.files|keys[]' "$runtime" | LC_ALL=C sort)
  readarray -t files < <(find "$jobdir/build/runtime" -mindepth 1 -maxdepth 1 -type f -printf '%f\n' | LC_ALL=C sort)
  [[ "${keys[*]}" == "${files[*]}" ]] || die "Extra or missing runtime files"
  [[ $(find "$jobdir/build/runtime" -mindepth 1 -maxdepth 1 ! -type f -printf x) == "" ]] ||
      die "Unexpected runtime entry"
  jq -n --arg pin "$(sha "$runtime")" --arg removal_pin "$(sha "$jobdir/removal/receipt.json")" \
     --arg selection "$(sha "$jobdir/selected.json")" --arg build "$jobdir/build" \
     --arg parent_decision "$(sha "$jobdir/parent.json")" \
     --slurpfile link "$runtime" --slurpfile removal "$jobdir/removal/receipt.json" \
     '{build:$build,argv:["INPUT.json","OUTPUT.json"],runtime_link_sha256:$pin,
       runtime_link:$link[0],selected_sha256:$selection,parent_decision_sha256:$parent_decision,
       exact_removal_sha256:$removal_pin,exact_removal:$removal[0]}' > "$out/runtime.json"
)

member_run() {
  local engine=$1 freeze=$2 item=$3 results=$4 control=$5
  local job catalog parent jobdir out fixtures positive=0 refused=0 score_exit=0 swapped=null retention=false started positive_ms=0
  job=$(jq -er .member.job "$item")
  [[ "$job" =~ ^[A-Za-z0-9_-]+$ ]] || die "Unsafe job path"
  out="$results/jobs/$job"
  mkdir "$out"
  if [[ $(jq -er .first_freeze_status "$item") != ready ]]; then
    jq '{job:.member.job, logical_id:.member.logical_id, group,family:.member.family,operation,
         state:"held",frozen_rows,reason,rule,reference_class,excluded_duplicate_vectors,excluded_wire_vectors,
         valid_program_invocations:0,invalid_program_invocations:0,passed_rows:0}' "$item" > "$out/result.json"
    return
  fi
  fixtures="$freeze/frozen/cases/$job"
  catalog=$(jq -er .stage.sha256 "$freeze/baseline.json")
  parent=$(jq -er .parent.sha256 "$freeze/baseline.json")
  jobdir="$(jq -er .retained_program_root "$freeze/baseline.json")/$job"
  if ! bash -e "$here/expanded_bulk_acceptance.sh" verify-member "$item" "$catalog" "$jobdir" "$out" "$parent" >"$out/verify.stdout" 2>"$out/verify.stderr"; then
    jq --rawfile detail "$out/verify.stderr" '{job:.member.job,logical_id:.member.logical_id,group,operation,
      family:.member.family,state:"held",reason:"retained_executable_or_runtime_pin_unavailable",detail:$detail,
      frozen_rows,reference_class,valid_program_invocations:0,invalid_program_invocations:0,passed_rows:0}' "$item" > "$out/result.json"
    return
  fi
  mkdir "$out/actual" "$out/refusal"
  started=$(date +%s%3N)
  invoke "$jobdir/build" "$fixtures/input.json" "$out/actual" || positive=$?
  positive_ms=$(( $(date +%s%3N) - started ))
  if [[ $positive == 0 && -f "$out/actual/output.json" ]]; then
    "$engine" score "$fixtures/input.json" "$fixtures/signature.json" "$fixtures/expected.json" "$out/actual/output.json" > "$out/score.json" || score_exit=$?
    if [[ $control == "$job" && -f "$fixtures/swapped.json" && $score_exit == 0 ]]; then
      swapped=0
      "$engine" score "$fixtures/input.json" "$fixtures/signature.json" "$fixtures/swapped.json" "$out/actual/output.json" > "$out/swapped-score.json" || swapped=$?
    fi
  else
    score_exit=2
  fi
  printf '%s\n' 'candidate must preserve these sentinel bytes' > "$out/refusal/sentinel"
  cp "$out/refusal/sentinel" "$out/refusal/output.json"
  invoke "$jobdir/build" "$fixtures/invalid.json" "$out/refusal" || refused=$?
  if [[ $refused != 0 && $refused != 124 && $refused -lt 128 ]] &&
     cmp -s "$out/refusal/sentinel" "$out/refusal/output.json"; then retention=true; fi
  [[ -s "$out/score.json" ]] || printf '%s\n' '{"passed_rows":0}' > "$out/score.json"
  jq --slurpfile score "$out/score.json" --argjson valid "$positive" --argjson invalid "$refused" \
     --argjson elapsed "$positive_ms" --argjson retention "$retention" --argjson swap "$swapped" \
     --argjson score_exit "$score_exit" '
    {job:.member.job,logical_id:.member.logical_id,group,family:.member.family,operation,rule,reference_class,
     frozen_rows,passed_rows:$score[0].passed_rows,valid_program_invocations:1,invalid_program_invocations:1,
     valid_exit:$valid,invalid_exit:$invalid,valid_wall_ms:$elapsed,preserved_output_on_invalid:$retention,
     swapped_expected_scorer_exit:$swap, score_exit:$score_exit,
     state:(if $valid==0 and $score_exit==0 and $retention then "passed"
            elif $score[0].passed_rows>0 then "partly_tested" else "failed" end),
     reason:(if $valid!=0 then "fresh_in_domain_file_refused_or_execution_failed"
             elif $score_exit!=0 then "observed_results_differ_from_frozen_reference"
             elif ($retention|not) then "invalid_input_did_not_prove_output_preservation" else null end)}
  ' "$item" > "$out/result.json"
}

replay() {
  local engine=$1 engine_sha=$2 freeze=$3 freeze_sha=$4 results=$5 workers=$6 stage control catalog started
  [[ "$workers" =~ ^[1-8]$ ]] || die "Use one to eight worker slots"
  pin "$engine" "$engine_sha"
  pin "$freeze/FREEZE.sha256" "$freeze_sha"
  [[ "$engine_sha" == "$(cat "$freeze/engine.sha256")" ]] || die "Scorer differs from the freeze"
  (cd "$freeze" && sha256sum --quiet --strict -c FREEZE.sha256)
  stage=$(jq -er .stage.path "$freeze/baseline.json")
  catalog=$(jq -er .stage.sha256 "$freeze/baseline.json")
  pin "$stage/manifest.json" "$catalog"
  mkdir "$results"
  mkdir "$results/jobs" "$results/items" "$results/workers"
  jq -c '.jobs[]' "$freeze/frozen/plan.json" |
    while IFS= read -r item; do
      job=$(jq -er .member.job <<< "$item")
      [[ "$job" =~ ^[A-Za-z0-9_-]+$ ]] || die "Unsafe job path"
      printf '%s\n' "$item" > "$results/items/$job.json"
    done
  control=$(jq -r '[.jobs[]|select(.value_swap_control==true and .reference_class=="independent_model")|.member.job]|first//""' "$freeze/frozen/plan.json")
  started=$(date +%s%3N)
  find "$results/items" -mindepth 1 -maxdepth 1 -type f -print0 | sort -z |
    xargs -0 -r -P "$workers" -I@ bash -c '"$1" member "$2" "$3" "$6" "$4" "$5" > "$4/workers/$(basename "$6").log" 2>&1' _ \
      "$here/expanded_bulk_acceptance.sh" "$engine" "$freeze" "$results" "$control" @
  assemble "$freeze" "$results" "$workers" "$control" "$(( $(date +%s%3N) - started ))"
}

assemble() {
  local freeze=$1 results=$2 workers=$3 control=$4 wall=$5
  find "$results/jobs" -name result.json -print0 | sort -z | xargs -0 jq -s '.' > "$results/members.json"
  jq -e --slurpfile plan "$freeze/frozen/plan.json" '
    (map(.job)|sort)==($plan[0].jobs|map(.member.job)|sort)
  ' "$results/members.json" >/dev/null || die "Incomplete or crossed replay dispositions"
  jq -n --slurpfile m "$results/members.json" --slurpfile b "$freeze/baseline.json" \
     --argjson wall "$wall" --argjson parallel "$workers" --arg control "$control" '
    def sum(f): map(f)|add//0;
    ($m[0]) as $m |
    {denominator:($b[0].jobs|length),baseline_already_supplemented:([$b[0].jobs[]|select(.baseline_category=="already_supplemented")]|length),
     baseline_delivered_without_supplement:([$b[0].jobs[]|select(.baseline_category=="eligible_expansion")]|length),members_in_this_run:($m|length),other_original_dispositions:([$b[0].jobs[]|select(.baseline_category=="not_delivered")]|length),
     new_tested_ids:([$m[]|select(.valid_program_invocations>0)|.logical_id]|unique|length),
     new_passing_ids:([$m[]|select(.state=="passed")|.logical_id]|unique|length),
     new_passing_independent_ids:([$m[]|select(.state=="passed" and .reference_class=="independent_model")|.logical_id]|unique|length),
     new_passing_differential_ids:([$m[]|select(.state=="passed" and .reference_class=="original_engine_differential")|.logical_id]|unique|length),
     fresh_rows_frozen:($m|sum(.frozen_rows)),rows_with_returned_positive_output:([$m[]|select(.valid_exit==0)]|sum(.frozen_rows)),
     fresh_passing_rows:($m|sum(.passed_rows)),native_launches:($m|sum(.valid_program_invocations)+sum(.invalid_program_invocations)),
     preserved_output_refusals:([$m[]|select(.preserved_output_on_invalid)]|length),
     wall_ms:$wall,worker_slots:$parallel,
     limits:{wall_seconds_per_invocation:24,cpu_seconds_per_invocation:12,address_space_bytes:1073741824,file_bytes:1048576,network:"unshared"},
     swapped_expected_control:($m|map(select(.job==$control))|first|if . then {job,exit:.swapped_expected_scorer_exit} else null end),
     dispositions:($m|group_by([.family,.reference_class,.state])|map({family:.[0].family,
       class:.[0].reference_class,state:.[0].state,members:length,rows:sum(.frozen_rows),passed_rows:sum(.passed_rows)})),
     new_staged_additions:0}
    ' > "$results/scorecard.json"
}

case ${1:-} in
  freeze) [[ $# == 6 ]] || die "freeze POLICY POLICY_SHA SCORER SCORER_SHA NEW_FREEZE"; shift; freeze "$@" ;;
  replay) [[ $# == 7 ]] || die "replay SCORER SCORER_SHA FREEZE FREEZE_SHA NEW_RESULTS WORKERS"; shift; replay "$@" ;;
  assemble) [[ $# == 6 ]] || die "assemble FREEZE RESULTS WORKERS CONTROL WALL_MS"; shift; assemble "$@" ;;
  member) shift; member_run "$@" ;;
  verify-member) shift; verify_build "$@" ;;
  *) die "Use freeze or replay with a new scratch output directory" ;;
esac
