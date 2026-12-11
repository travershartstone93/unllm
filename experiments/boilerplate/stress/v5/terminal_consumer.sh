#!/usr/bin/env bash
# One ordinary downstream invocation for a terminal return and its pinned policy.
set -euo pipefail
export PATH=/usr/bin LC_ALL=C
sha() { sha256sum < "$1" | cut -d' ' -f1; }
die() { printf '%s\n' "$*" >&2; exit 2; }
check_pin() {
  [[ "$2" =~ ^[0-9a-f]{64}$ && -f "$1" && $(sha "$1") == "$2" ]] || die "Missing or crossed pin: $1"
}
tool() {
  local policy=$1 key=$2 file digest
  IFS=$'\t' read -r file digest < <(jq -er --arg key "$key" '.tools[$key]|[.path,.sha256]|@tsv' "$policy")
  check_pin "$file" "$digest"
  [[ -x "$file" ]] || die "Non-executable tool: $file"
  printf '%s\n' "$file"
}

corpus() {
  local directory=$1 package=$2 pin=$3
  mkdir -p "$directory/boilerplate/file-build/$pin"
  ln -s "$package" "$directory/boilerplate/active"
  jq -cn --arg pin "$pin" --arg compiler "$compiler" --arg sha "$(sha "$compiler")" \
    '{schema:"unllm.file-build-profile/1",catalog_sha256:$pin,compiler:{path:$compiler,sha256:$sha}}' \
    > "$directory/boilerplate/file-build/$pin/profile.json"
}

build() {
  local arm=$1 spec=$2 dir=$3 code=0 package
  local -a mounts=()
  mkdir -p "$dir/home"
  case "$arm" in
    parent)
      package=$parent
      mounts=(--ro-bind "$output/bundles/parent" "$parent/bundle")
      ;;
    stage)
      package=$stage
      mounts=(--ro-bind "$output/bundles/stage" "$stage/bundle")
      ;;
    removed)
      package=$stage
      mounts=(--ro-bind "$output/bundles/stage" "$stage/bundle"
          --ro-bind "$dir/scratch.sqlite" "$stage/contracts.sqlite"
          --ro-bind "$dir/scratch-manifest.json" "$stage/manifest.json")
      ;;
    *) die "Invalid build arm" ;;
  esac
  [[ $(sha "$package/manifest.json") == "$([[ $arm == parent ]] && printf %s "$parent_pin" || printf %s "$stage_pin")" ]] ||
    die "Catalog moved before ordinary build"
  printf '%s\0' "$cli" --spec "$spec" > "$dir/argv.nul"
  timeout 120 bwrap --unshare-net --die-with-parent --ro-bind / / --dev-bind /dev /dev --proc /proc --tmpfs /tmp \
    "${mounts[@]}" --bind "$dir" "$dir" --chdir "$dir" --clearenv \
    --setenv PATH /usr/bin --setenv LANG C.UTF-8 --setenv HOME "$dir/home" --setenv XDG_DATA_HOME "$dir/home/data" \
    --setenv CORPUS_ROOT "$dir/corpus" --setenv UNLLM_MODEL off --setenv UNLLM_NO_SERVER 1 -- \
    "$cli" --spec "$spec" > "$dir/cli.json" 2> "$dir/cli.stderr" || code=$?
  printf '%s\n' "$code" > "$dir/cli.exit"
}

check_refusal() {
  local dir=$1 pin=$2 mode=$3 spec=$4 job report decision
  report="$dir/cli.json"
  jq -e --arg catalog "$pin" --arg spec "$(sha "$spec")" '
    .schema=="unllm.installed-file-build/1" and .catalog_sha256==$catalog
      and .specification_sha256==$spec and (has("program")|not)
  ' "$dir/cli.json" >/dev/null || return 1
  job=$(jq -er .job "$dir/cli.json") || return 1
  [[ "$job" == "$dir/"* && ! -e "$job/program" && ! -e "$job/emission.json" ]] || return 1
  if [[ "$mode" == removed ]]; then
    [[ $(cat "$dir/cli.exit") == 1 ]] || return 1
    jq -e '.exit==1 and (.diagnostic|contains("Qualified binding absent from SQLite"))' "$report" >/dev/null
  else
    [[ $(cat "$dir/cli.exit") == 2 ]] || return 1
    decision=$(jq -er 'select(.exit==2)|.decision' "$report") || return 1
    [[ "$decision" == "$job/decision.json" ]] || return 1
    jq -e --arg catalog "$pin" '.catalog_sha256==$catalog and .status=="no_qualified_provider"
        and .search_complete==true and .development_only==false and .selected==null' "$decision" >/dev/null
  fi
}

checked_application() {
  local dir=$1 plan=$2 spec=$3 pin program build
  [[ $(cat "$dir/cli.exit") == 0 ]]
  program=$(jq -er .program "$dir/cli.json")
  [[ "$program" == "$dir/"* && $(realpath "$program") == "$program" && -x "$program" ]]
  pin=$(sha "$program")
  jq -e --arg catalog "$stage_pin" --arg exe "$pin" --arg spec "$(sha "$spec")" '
    .schema=="unllm.installed-file-build/1" and .exit==0 and .catalog_sha256==$catalog
      and .program_sha256==$exe and .specification_sha256==$spec and .arguments==["INPUT","OUTPUT"]
  ' "$dir/cli.json" >/dev/null
  build=$(dirname "$program")
  verify_program "$program" "$plan" "$build/decision.json" "$build/runtime-link.json" "$dir/verified-build.json"
}

verify_program() {
  local program=$1 plan=$2 decision=$3 link=$4 result=$5 build pin file digest emission boxed=false
  [[ $(realpath "$program") == "$program" && -x "$program" ]]
  pin=$(sha "$program")
  build=$(dirname "$program")
  emission="$(dirname "$decision")/emission.json"
  jq -e --arg catalog "$stage_pin" --slurpfile plan "$plan" '
    .catalog_sha256==$catalog and .status=="selected" and .development_only==false
    and .selected.qualified==$plan[0].binding and .selected.descriptor==$plan[0].descriptor
  ' "$decision" >/dev/null
  jq -e --slurpfile plan "$plan" '
    .providers|length==1 and .[0].status=="complete"
    and (.[0].plan.steps|map(.provider))==[$plan[0].binding.key.binding_id]
  ' "$emission" >/dev/null
  if [[ $(jq -r '.wire//""' "$plan") == boxed_json ]]; then boxed=true; fi
  jq -e --argjson boxed "$boxed" --arg catalog "$stage_pin" --arg exe "$pin" --slurpfile plan "$plan" '
    .catalog_sha256==$catalog and .program_sha256==$exe and .binding==$plan[0].binding.key.binding_id and
    (if $boxed then .schema=="unllm.boxed-file-link/1" and .logical_id==$plan[0].binding.logical_id and
       .runtime.files[$plan[0].boxed_evidence.module]==$plan[0].boxed_evidence.module_sha256
     else .schema=="unllm.standard-program-link/1" and .runtime==$plan[0].descriptor.runtime end)
  ' "$link" >/dev/null
  if [[ "$boxed" == true ]]; then
    jq -e --slurpfile inventory "$output/inventory.json" '.runtime.files==$inventory[0].boxed_runtime_files' "$link" >/dev/null
  fi
  while IFS=$'\t' read -r file digest; do
    if [[ "$boxed" == true ]]; then
      [[ "$file" =~ ^([A-Za-z0-9][A-Za-z0-9_.+-]*/)*[A-Za-z0-9][A-Za-z0-9_.+-]*$ && "$file" != *..* ]]
    else
      [[ "$file" =~ ^[A-Za-z0-9][A-Za-z0-9_.+-]{0,127}$ && "$file" != *..* ]]
    fi
    check_pin "$build/runtime/$file" "$digest"
    [[ $(realpath "$build/runtime/$file") == "$build/runtime/$file" ]]
  done < <(jq -er '.runtime.files|to_entries[]|[.key,.value]|@tsv' "$link")
  [[ $(find "$build/runtime" -mindepth 1 -type f -printf '%P\n' | LC_ALL=C sort) == \
     "$(jq -er '.runtime.files|keys[]' "$link" | LC_ALL=C sort)" ]]
  # The product is invoked with its emitted runtime; archive its proof in the batch directory.
  jq -n --arg program "$program" --arg pin "$pin" --arg runner "$(sha "$cli")" \
     --arg decision "$decision" --arg decision_pin "$(sha "$decision")" --arg emission "$(sha "$emission")" \
     --arg link_pin "$(sha "$link")" --arg link_path "$link" --slurpfile link "$link" \
     '{path:$program,sha256:$pin,argv:["INPUT","OUTPUT"],installed_cli_sha256:$runner,
       decision:{path:$decision,sha256:$decision_pin},emission_sha256:$emission,
       runtime_link_sha256:$link_pin,runtime_link_path:$link_path,runtime:$link[0]}' > "$result"
}

prepare_cache() {
  local policy=$1 file digest schema
  : > "$output/cache.jsonl"
  while IFS=$'\t' read -r file digest; do
    check_pin "$file" "$digest"
    schema=$(jq -er .schema "$file")
    if [[ "$schema" == unllm.terminal-consumer-artifact-index/1 ]]; then
      jq -c '.artifacts[]' "$file" >> "$output/cache.jsonl"
    else
      # Read the published ordinary file-delivery receipt directly. The cache
      # match below still checks the exact compiled program and runtime closure.
      jq -ec '
        .comparison|select(.schema=="unllm.ordinary-file-conversion-comparison/1") |
        {catalog_sha256:.successor.catalog_sha256, spec_sha256:.successor.spec_sha256,
         installed_cli_sha256:.installed.cli_sha256, installed_worker_sha256:.installed.worker_sha256,
         program:.successor.program,decision:.successor.decision,runtime_link:.successor.runtime_link}
      ' "$file" >> "$output/cache.jsonl"
    fi
  done < <(jq -r '.artifact_receipts[]?|[.path,.sha256]|@tsv' "$policy")
}

attach_parent_comparison() {
  local inventory=$1 index=$2 pin=$3 destination=$4 evidence verified file digest
  check_pin "$index" "$pin"
  verified=$(jq -en --slurpfile i "$inventory" --slurpfile p "$index" --arg pin "$pin" '
    $i[0] as $i | $p[0] as $p |
    def ordered:
      if type=="object" then to_entries|sort_by(.key)|map(.value|=ordered)|from_entries
      elif type=="array" then map(ordered) else . end;
    def identity:
      [.operation,.standard_sha256,.standard_anchor,(.signature|ordered)]|tojson;
    if $i.schema!="unllm.terminal-consumer-inventory/1" or $p.schema!="unllm.ordinary-parent-comparison-index/1"
      or $i.parent!=$p.parent then error("Crossed parent comparison or inventory")
    elif ([$p.members[].identity|identity]|unique|length)!=($p.members|length)
      then error("Ambiguous parent comparison identity")
    else
      ($p.members|INDEX(.identity|identity)) as $map |
      {schema:"unllm.terminal-parent-comparison/1",stage:$i.stage,parent:$i.parent,parent_index_sha256:$pin,
       members:[$i.members[] | . as $row | $map[($row.descriptor|identity)] as $prior |
          {job,binding,comparison:(if $prior==null or $row.candidate.declaration!=$prior.signed_declaration then
                          null else $prior end)}]}
    end') || die "Parent comparison does not join this terminal"
  evidence=$(jq -r '.members[].comparison.observations[]?|[.path,.sha256]|@tsv' <<< "$verified")
  if [[ -n "$evidence" ]]; then
    while IFS=$'\t' read -r file digest; do check_pin "$file" "$digest"; done <<< "$evidence"
  fi
  printf '%s\n' "$verified" > "$destination"
}

reuse_application() {
  local cache=$1 plan=$2 result=$3 field file digest
  for field in program decision runtime_link; do
    IFS=$'\t' read -r file digest < <(jq -er --arg field "$field" '.[$field]|[.path,.sha256]|@tsv' <<< "$cache")
    check_pin "$file" "$digest"
  done
  verify_program "$(jq -er .program.path <<< "$cache")" "$plan" \
    "$(jq -er .decision.path <<< "$cache")" "$(jq -er .runtime_link.path <<< "$cache")" "$result"
}

remove_binding() {
  local id=$1 spec=$2 dir=$3 scratch_pin original
  [[ "$id" =~ ^[0-9a-f]{64}$ ]]
  mkdir "$dir"
  original=$(sha "$stage/contracts.sqlite")
  check_pin "$stage/contracts.sqlite" "$(jq -er '.files["contracts.sqlite"]' "$stage/manifest.json")"
  cp -- "$stage/contracts.sqlite" "$dir/scratch.sqlite"
  chmod u+w "$dir/scratch.sqlite"
  [[ $(sqlite3 "$dir/scratch.sqlite" "DELETE FROM binding WHERE logical_id = '$id'; SELECT changes();") == 1 ]]
  jq --arg sqlite "$(sha "$dir/scratch.sqlite")" '.files["contracts.sqlite"]=$sqlite' \
    "$stage/manifest.json" > "$dir/scratch-manifest.json"
  scratch_pin=$(sha "$dir/scratch-manifest.json")
  corpus "$dir/corpus" "$stage" "$scratch_pin"
  build removed "$spec" "$dir"
  check_refusal "$dir" "$scratch_pin" removed "$spec"
  check_pin "$stage/contracts.sqlite" "$original"
  jq -n --arg logical "$id" --arg stage "$stage_pin" --arg modified "$scratch_pin" \
    '{logical_id:$logical,original_stage_sha256:$stage,scratch_stage_sha256:$modified,
      removed_rows:1,ordinary_refused_before_compile:true}' > "$dir/result.json"
  rm -- "$dir/scratch.sqlite"
}

invoke() {
  local program=$1 input=$2 out=$3 profile=$4 wire=${5:-} code=0
  local -a guard=() runtime=()
  if [[ "$profile" == null ]]; then
    guard=(/usr/bin/prlimit --cpu=12:12 --core=0 --as=1073741824:1073741824 --fsize=1048576:1048576 --)
  fi
  if [[ "$wire" == boxed_json ]]; then
    runtime=(--tmpfs /opt --ro-bind "$(dirname "$program")/runtime" /opt/brick-boxed --setenv GSETTINGS_BACKEND memory)
  fi
  timeout 30 bwrap --unshare-net --die-with-parent --ro-bind / / --dev-bind /dev /dev --proc /proc --tmpfs /tmp \
    --bind "$out" "$out" --chdir "$out" --clearenv --setenv PATH /usr/bin --setenv LANG C.UTF-8 --setenv HOME /tmp "${runtime[@]}" -- \
    "${guard[@]}" /usr/bin/sh -c 'printf "launched\n" > "$1"; shift; exec "$@"' sh \
    "$out/launched" "$program" "$input" "$out/actual" > "$out/stdout" 2> "$out/stderr" || code=$?
  printf '%s\n' "$code" > "$out/exit"
}

replay_case() {
  local meta=$1 wire=$2 program=$3 profile=$4 dir=$5 out=$6 rc passed=false launched=false rows=0 independent=0 pixels=0
  local ref="$dir/expected.json"
  [[ "$wire" != visible_rgba ]] || ref="$dir/expected.png"
  mkdir "$out"
  check_pin "$dir/input" "$(jq -er .input_sha256 <<< "$meta")"
  if [[ $(jq -r .refuse <<< "$meta") == true ]]; then
    if [[ $(jq -r .existing_destination <<< "$meta") == true ]]; then
      printf '%s\n' 'existing destination bytes' > "$out/prior"
      cp "$out/prior" "$out/actual"
    fi
    invoke "$program" "$dir/input" "$out" "$profile" "$wire"
    rc=$(cat "$out/exit")
    if [[ "$rc" == 1 && -f "$out/launched" ]]; then
      if [[ -f "$out/prior" ]]; then
        cmp -s "$out/prior" "$out/actual" && passed=true
      else
        [[ ! -e "$out/actual" ]] && passed=true
      fi
    fi
  else
    check_pin "$ref" "$(jq -er .expected_sha256 <<< "$meta")"
    invoke "$program" "$dir/input" "$out" "$profile" "$wire"
    rc=$(cat "$out/exit")
    local score_wire
    score_wire=$(jq -er --arg default "$wire" '.score_wire // $default' <<< "$meta")
    if [[ "$rc" == 0 ]] && timeout 12 "$reference" score "$score_wire" "$ref" "$out/actual" "$out/score.json" 2>"$out/score.stderr"; then
      passed=true
      rows=$(jq -r .rows <<< "$meta")
      independent=$(jq -r .independent_rows <<< "$meta")
      pixels=$(jq -r '.pixels_compared//0' "$out/score.json")
    fi
  fi
  if [[ -f "$out/launched" ]]; then launched=true; fi
  jq -cn --argjson meta "$meta" --argjson pass "$passed" --argjson rc "$rc" --argjson rows "$rows" \
    --argjson independent "$independent" --argjson pixels "$pixels" --argjson launched "$launched" '
    $meta + {passed:$pass,exit:$rc,launched:$launched,passed_rows:$rows,independently_read_signed_rows:$independent,pixels_compared:$pixels}
  ' > "$out/result.json"
}

worker() {
  local id=$1 p="$output/plan/$1" dir="$output/members/$1" spec state wire profile program meta ordinal
  local reusable materialization spec_key installer worker_pin
  mkdir "$dir"
  spec="$p/spec.json"
  plan="$p/plan.json"
  state=$(jq -er .state "$plan")
  if [[ "$state" != ready ]]; then jq '. + {state:"held",ordinary_invocations:0}' "$plan" > "$dir/result.json"; return; fi
  check_pin "$spec" "$(jq -er .spec_sha256 "$plan")"
  corpus "$dir/parent/corpus" "$parent" "$parent_pin"
  build parent "$spec" "$dir/parent"
  check_refusal "$dir/parent" "$parent_pin" parent "$spec"
  # The installed request path hashes compact spec bytes without a trailing
  # newline. Existing textual spec files also have their separate raw pin.
  spec_key=$(jq -cSj . "$spec" | sha256sum | cut -d' ' -f1)
  installer=$(sha "$cli")
  worker_pin=$(jq -er .sha256 "$output/worker-pin.json")
  reusable=$(jq -sc --arg stage "$stage_pin" --arg spec "$spec_key" --arg cli "$installer" --arg worker "$worker_pin" '
    map(select(.catalog_sha256==$stage and .spec_sha256==$spec
      and .installed_cli_sha256==$cli and .installed_worker_sha256==$worker))|first//null
  ' "$output/cache.jsonl")
  if [[ "$reusable" == null ]]; then
    corpus "$dir/stage/corpus" "$stage" "$stage_pin"
    build stage "$spec" "$dir/stage"
    checked_application "$dir/stage" "$plan" "$spec"
    materialization=ordinary_installed_build
  else
    mkdir "$dir/stage"
    printf '%s\n' "$reusable" > "$dir/stage/reused-identity.json"
    reuse_application "$reusable" "$plan" "$dir/stage/verified-build.json"
    materialization=content_verified_reuse
  fi
  program=$(jq -er .path "$dir/stage/verified-build.json")
  profile=$(jq -cr '.runtime.execution_profile//null' "$dir/stage/verified-build.json")
  if [[ "$profile" != null ]]; then
    jq -e '.schema=="unllm.standard-execution-profile/1" and .network==false and .cpu_seconds<=12
      and .wall_time_ms<=24000 and .address_space_bytes<=1476395008 and .file_size_bytes<=4194304
      and .core_file_bytes==0' <<< "$profile" >/dev/null
  fi
  remove_binding "$id" "$spec" "$dir/removed"
  wire=$(jq -er .wire "$plan")
  while IFS= read -r meta; do
    ordinal=$(jq -er .index <<< "$meta")
    replay_case "$meta" "$wire" "$program" "$profile" "$p/case-$ordinal" "$dir/case-$ordinal"
  done < <(jq -c '.cases[]' "$plan")
  find "$dir" -path '*/case-*/result.json' -print0 | sort -z | xargs -0 jq -s 'sort_by(.index)' > "$dir/cases.json"
  jq --slurpfile cases "$dir/cases.json" --slurpfile program "$dir/stage/verified-build.json" \
    --slurpfile removal "$dir/removed/result.json" --arg materialization "$materialization" --arg spec "$spec_key" \
    --arg worker "$worker_pin" '
    . + {cases:$cases[0],state:(if all($cases[0][];.passed) then "passed" else "case_failure" end),
         program:$program[0],materialization:$materialization,removal:$removal[0],canonical_spec_sha256:$spec,
         installed_worker_sha256:$worker,
         parent_no_qualified_provider:true,ordinary_invocations:([$cases[0][]|select(.launched)]|length)}
  ' "$plan" > "$dir/result.json"
}

refuse_before_launch() {
  local pin=$1 phase=$2 detail=$3
  jq -n --arg pin "$pin" --arg phase "$phase" --rawfile detail "$detail" \
    --slurpfile source_view <(if [[ -f "$output/source-view.json" ]]; then cat "$output/source-view.json"; else printf 'null\n'; fi) '
    {state:"refused_before_launch",phase:$phase,return_sha256:$pin,detail:$detail,ordinary_invocations:0,
     installed_build_invocations:0,actual_executions:0,source_view:$source_view[0]}' > "$output/receipt.json"
  return 2
}

load_tools() {
  local policy=$1 file digest
  verifier=$(tool "$policy" verifier)
  reference=$(tool "$policy" reference)
  cli=$(tool "$policy" installed_cli)
  compiler=$(tool "$policy" compiler)
  IFS=$'\t' read -r file digest < <(jq -er '.installed_worker|[.path,.sha256]|@tsv' "$policy")
  check_pin "$file" "$digest"
  [[ "$file" == "$(dirname "$cli")/v5-semantic-build" ]] || die "Installed worker is outside the CLI prefix"
}

verify_inventory() {
  local policy=$1 policy_pin=$2 terminal=$3 terminal_pin=$4 inventory=$5
  "$verifier" terminal-inventory "$policy" "$policy_pin" "$terminal" "$terminal_pin" "$inventory" \
    > "$output/verify.stdout" 2>"$output/verify.stderr"
}

source_namespace() {
  local policy=$1 policy_pin=$2 terminal=$3 terminal_pin=$4 started=$5
  local projector path source exists view_pin inventory_pin directory
  local -a sandbox=(/usr/bin/bwrap --unshare-net --die-with-parent --ro-bind / / --dev-bind /dev /dev
                    --proc /proc --tmpfs /tmp --bind "$output" "$output" --chdir "$output")
  local -A overlays=()
  projector=$(tool "$policy" source_projection)
  inventory_pin=$(sha "$output/inventory.json")
  if ! timeout 120 "$projector" plan "$policy" "$policy_pin" "$output/inventory.json" "$inventory_pin" \
        "$output/source-view.json" > "$output/source-view.stdout" 2>"$output/source-view.stderr"; then
    refuse_before_launch "$terminal_pin" source_projection "$output/source-view.stderr"
    return
  fi
  while IFS=$'\t' read -r source path exists; do
    directory=$(dirname "$path")
    if [[ "$exists" == false && -z ${overlays["$directory"]+listed} ]]; then
      sandbox+=(--overlay-src "$directory" --tmp-overlay "$directory")
      overlays["$directory"]=1
    fi
    sandbox+=(--ro-bind "$source" "$path")
  done < <(jq -r '.objects[]|select(.state=="mount_verified_object")|[.source,.destination,.destination_exists]|@tsv' "$output/source-view.json")
  for path in "${!overlays[@]}"; do sandbox+=(--remount-ro "$path"); done
  view_pin=$(sha "$output/source-view.json")
  local code=0
  "${sandbox[@]}" -- "$(realpath "$0")" --source-namespace "$policy" "$policy_pin" "$terminal" "$terminal_pin" \
    "$output" "$inventory_pin" "$view_pin" "$started" > "$output/source-namespace.stdout" 2>"$output/source-namespace.stderr" || code=$?
  if [[ ! -f "$output/receipt.json" && ! -d "$output/members" ]]; then
    refuse_before_launch "$terminal_pin" source_namespace "$output/source-namespace.stderr"
    return
  fi
  return "$code"
}

main() {
  [[ $# == 5 ]] || die "Usage: terminal_consumer.sh POLICY POLICY_SHA RETURN RETURN_SHA NEW_WORKDIR"
  local policy policy_pin=$2 return_file return_pin=$4 started terminal terminal_pin projector
  policy=$(realpath "$1"); return_file=$(realpath "$3"); output=$(realpath -m "$5")
  check_pin "$policy" "$policy_pin"
  check_pin "$return_file" "$return_pin"
  check_pin "$(realpath "$0")" "$(jq -er .runner_sha256 "$policy")"
  mkdir "$output"
  started=$(date +%s%3N)
  load_tools "$policy"
  jq -er .installed_worker "$policy" > "$output/worker-pin.json"
  terminal=$return_file; terminal_pin=$return_pin
  if jq -e 'has("source_view")' "$policy" >/dev/null; then
    projector=$(tool "$policy" source_projection)
    if ! "$projector" unwrap "$policy" "$policy_pin" "$return_file" "$return_pin" "$output/terminal-reference.json" \
          > "$output/terminal-reference.stdout" 2>"$output/terminal-reference.stderr"; then
      refuse_before_launch "$return_pin" producer_envelope "$output/terminal-reference.stderr"
      return
    fi
    IFS=$'\t' read -r terminal terminal_pin < <(jq -er '[.path,.sha256]|@tsv' "$output/terminal-reference.json")
  fi
  if ! verify_inventory "$policy" "$policy_pin" "$terminal" "$terminal_pin" "$output/inventory.json"; then
    refuse_before_launch "$return_pin" terminal_verification "$output/verify.stderr"
    return
  fi
  if jq -e 'has("source_view")' "$policy" >/dev/null; then
    source_namespace "$policy" "$policy_pin" "$terminal" "$terminal_pin" "$started"
  else
    consume_inventory "$policy" "$policy_pin" "$started"
  fi
}

consume_in_namespace() {
  [[ $# == 8 ]] || die "Expected verified terminal and source namespace arguments"
  local policy=$1 policy_pin=$2 terminal=$3 terminal_pin=$4 inventory_pin=$6 view_pin=$7 started=$8 file digest
  output=$5
  check_pin "$policy" "$policy_pin"
  check_pin "$(realpath "$0")" "$(jq -er .runner_sha256 "$policy")"
  check_pin "$terminal" "$terminal_pin"
  check_pin "$output/inventory.json" "$inventory_pin"
  check_pin "$output/source-view.json" "$view_pin"
  while IFS=$'\t' read -r file digest; do check_pin "$file" "$digest"; done \
    < <(jq -r '.objects[]|[.destination,.expected_sha256]|@tsv' "$output/source-view.json")
  load_tools "$policy"
  if ! verify_inventory "$policy" "$policy_pin" "$terminal" "$terminal_pin" "$output/inventory-in-view.json"; then
    refuse_before_launch "$terminal_pin" terminal_verification_in_source_view "$output/verify.stderr"
    return
  fi
  check_pin "$output/inventory-in-view.json" "$inventory_pin"
  consume_inventory "$policy" "$policy_pin" "$started"
}

consume_inventory() {
  local policy=$1 policy_pin=$2 started=$3 inventory_count id code file digest parent_index=null
  IFS=$'\t' read -r parent parent_pin < <(jq -er '.parent|[.path,.sha256]|@tsv' "$output/inventory.json")
  IFS=$'\t' read -r stage stage_pin < <(jq -er '.stage|[.path,.sha256]|@tsv' "$output/inventory.json")
  inventory_count=$(jq -er .member_denominator "$output/inventory.json")
  if jq -e 'has("parent_comparison")' "$policy" >/dev/null; then
    IFS=$'\t' read -r file digest < <(jq -er '.parent_comparison|[.path,.sha256]|@tsv' "$policy")
    attach_parent_comparison "$output/inventory.json" "$file" "$digest" "$output/parent-comparison.json"
    parent_index=$(jq -cn --arg path "$output/parent-comparison.json" --arg sha "$(sha "$output/parent-comparison.json")" '
      {path:$path,sha256:$sha}')
  fi
  while IFS=$'\t' read -r file digest; do
    check_pin "$file" "$digest"
  done < <(jq -r '.reference_controls[]?|[.path,.sha256]|@tsv' "$policy")
  jq -c '.reference_controls//[]' "$policy" > "$output/reference-controls.json"
  prepare_cache "$policy"
  local -a reference_args=()
  if jq -e 'has("typed_expectations")' "$policy" >/dev/null; then
    IFS=$'\t' read -r file digest < <(jq -er '.typed_expectations|[.path,.sha256]|@tsv' "$policy")
    check_pin "$file" "$digest"
    cp -- "$file" "$output/typed-expectations.json"
    check_pin "$output/typed-expectations.json" "$digest"
    reference_args=("$output/typed-expectations.json")
  fi
  if jq -e 'has("boxed_expectations")' "$policy" >/dev/null; then
    IFS=$'\t' read -r file digest < <(jq -er '.boxed_expectations|[.path,.sha256]|@tsv' "$policy")
    check_pin "$file" "$digest"
    cp -- "$file" "$output/boxed-expectations.json"
    check_pin "$output/boxed-expectations.json" "$digest"
    if [[ ${#reference_args[@]} == 0 ]]; then reference_args=(-); fi
    reference_args+=("$output/boxed-expectations.json")
  fi
  if ! "$reference" prepare "$output/inventory.json" "$output/plan" "${reference_args[@]}" \
       > "$output/reference.stdout" 2>"$output/reference.stderr"; then
    refuse_before_launch "$(jq -er .return_sha256 "$output/inventory.json")" reference_preparation "$output/reference.stderr"
    return
  fi
  (cd "$output" && {
    sha256sum inventory.json cache.jsonl reference-controls.json worker-pin.json
    if [[ -e source-view.json ]]; then sha256sum source-view.json terminal-reference.json; fi
    if [[ -e typed-expectations.json ]]; then sha256sum typed-expectations.json; fi
    if [[ -e boxed-expectations.json ]]; then sha256sum boxed-expectations.json; fi
    find plan -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
  } > PLAN.sha256)
  mkdir "$output/members" "$output/bundles"
  for side in parent stage; do
    cp -a --reflink=auto "${!side}/bundle" "$output/bundles/$side"
    check_pin "$output/bundles/$side/SHA256SUMS" "$(jq -er .bundle_sha256 "${!side}/manifest.json")"
    (cd "$output/bundles/$side" && sha256sum --quiet --strict -c SHA256SUMS)
  done
  while IFS= read -r id; do
    [[ "$id" =~ ^[0-9a-f]{64}$ ]]
    code=0
    "$0" --worker "$cli" "$compiler" "$reference" "$output" "$stage" "$stage_pin" "$parent" "$parent_pin" "$id" \
       > "$output/members/$id.stdout" 2>"$output/members/$id.stderr" || code=$?
    if [[ $code != 0 ]]; then
      jq --argjson status "$code" --arg stderr "$output/members/$id.stderr" \
        '. + {state:"consumer_failure",exit:$status,diagnostic_log:$stderr,ordinary_invocations:0}' \
         "$output/plan/$id/plan.json" > "$output/members/$id/result.json"
    fi
  done < <(jq -er '.members[].binding.logical_id' "$output/inventory.json")
  find "$output/members" -mindepth 2 -maxdepth 2 -name result.json -print0 | sort -z | xargs -0 jq -s '.' > "$output/dispositions.json"
  jq -e --argjson count "$inventory_count" 'length==$count and (map(.binding.logical_id)|unique|length)==$count' "$output/dispositions.json" >/dev/null
  (cd "$output" && sha256sum --quiet --strict -c PLAN.sha256)
  jq --arg stage "$stage_pin" '{
    schema:"unllm.terminal-consumer-artifact-index/1",
    artifacts:[.[]|select(.state=="passed")|{catalog_sha256:$stage,spec_sha256:.canonical_spec_sha256,
      installed_cli_sha256:.program.installed_cli_sha256,installed_worker_sha256,
      program:(.program|{path,sha256}),decision:.program.decision,
      runtime_link:{path:.program.runtime_link_path,sha256:.program.runtime_link_sha256}}]
  }' "$output/dispositions.json" > "$output/artifact-index.json"
  jq -n --slurpfile d "$output/dispositions.json" --slurpfile i "$output/inventory.json" \
    --argjson installed_requests "$(find "$output/members" -type f -name argv.nul -printf x | wc -c)" \
    --argjson actual_executions "$(find "$output/members" -type f -path '*/case-*/launched' -printf x | wc -c)" \
    --argjson parent_comparison "$parent_index" \
    --arg policy "$policy_pin" --arg wall "$(( $(date +%s%3N) - started ))" --arg proof "$(sha "$output/PLAN.sha256")" '
    def sum(f): map(f)|add//0;
    ($d[0]) as $d | [$d[]|select(.state=="passed")] as $passed |
    {schema:"unllm.terminal-consumer-receipt/1",state:(if ($d|length)==($passed|length) then "checked" else "partly_checked" end),
     parent:$i[0].parent,stage:$i[0].stage,return_sha256:$i[0].return_sha256,policy_sha256:$policy,plan_sha256:$proof,
     member_denominator:$i[0].member_denominator,parent_exact_rows:$i[0].parent_exact_rows,stage_exact_rows:$i[0].stage_exact_rows,
     verified_ordinary_uses:($passed|length),parent_comparison:$parent_comparison,
     fresh_program_builds:([$d[]|select(.materialization=="ordinary_installed_build")]|length),
     reused_verified_programs:([$d[]|select(.materialization=="content_verified_reuse")]|length),
     installed_requests:$installed_requests,actual_executions:$actual_executions,
     ordinary_invocations:($d|sum(.ordinary_invocations)),held_or_failed_members:([$d[]|select(.state!="passed")]|length),
     positive_check_rows:([$d[].cases[]?|select(.passed)]|sum(.passed_rows//0)),
     independent_signed_reference_rows:([$d[].cases[]?|select(.passed)]|sum(.independently_read_signed_rows//0)),
     independently_modeled_rows:([$d[].cases[]?|select(.passed)]|sum(.modeled_rows//0)),
     original_engine_differential_rows:0,
     exact_removals:([$d[]|select(.removal.ordinary_refused_before_compile)]|length),
     passed_refusals:([$d[].cases[]?|select(.refuse and .passed)]|length),
     wall_ms:($wall|tonumber),manual_member_selections:0,model_calls:0,new_staged_additions:0,
     limits:{install_invocation_wall_seconds:120,program_wrapper_wall_seconds:30,
       ordinary_profile_max_cpu_seconds:12,ordinary_profile_max_file_bytes:4194304,
       ordinary_profile_max_address_bytes:1476395008,scoring_wall_seconds:12,network:"unshared"}}
  ' > "$output/receipt.json"
  if [[ -f "$output/source-view.json" ]]; then
    jq --slurpfile source "$output/source-view.json" '. + {source_view:$source[0]}' \
      "$output/receipt.json" > "$output/receipt-with-view.json"
    mv "$output/receipt-with-view.json" "$output/receipt.json"
  fi
  jq -e '.state=="checked"' "$output/receipt.json" > /dev/null || return 3
}

[[ "${BASH_SOURCE[0]}" == "$0" ]] || return 0

if [[ ${1:-} == --parent-comparison ]]; then
  [[ $# == 5 ]] || die "Usage: terminal_consumer.sh --parent-comparison INVENTORY INDEX INDEX_SHA OUTPUT"
  [[ ! -e "$5" ]] || die "Use a new output path"
  attach_parent_comparison "$2" "$3" "$4" "$5"
elif [[ ${1:-} == --source-namespace ]]; then
  shift
  consume_in_namespace "$@"
elif [[ ${1:-} == --worker ]]; then
  shift
  [[ $# == 9 ]] || die "Expected controlled worker arguments"
  cli=$1 compiler=$2 reference=$3 output=$4 stage=$5 stage_pin=$6 parent=$7 parent_pin=$8
  worker "$9"
else
  main "$@"
fi
