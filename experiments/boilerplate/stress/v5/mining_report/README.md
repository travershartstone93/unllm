# V5 mining report

`v5-mining-report` reads frozen receipts and catalog snapshots and emits JSON.
Each input descriptor supplies corpus-relative paths and SHA-256 pins. A
reference marked `root: "repo"` selects a checked-in review document. The JSON
output carries the descriptors, the tested identities, the evidence joins and
the cumulative counts. The tool leaves the inputs, queue and production pointer
read-only.

## Build and replay

Run from the checkout, with the corpus mounted. The build uses the project's
C++ JSON and SHA-256 helpers and the installed json-c, ICU and OpenSSL libraries.

```bash
set -euo pipefail
mining_corpus=/run/media/whisper/UNLLM_CORPUS/unllm
mining_run=$(mktemp -d "$mining_corpus/experiments/v5-mining-report-replay-XXXXXXXX")
mining_src=experiments/boilerplate/stress/v5
mining_inputs="$mining_src/mining_report"

c++ -std=c++20 -O2 -Wall -Wextra -Werror -Iinclude \
  "$mining_src/mining_report.cpp" src/symbolic/common.cpp \
  $(pkg-config --cflags --libs json-c icu-uc libcrypto) \
  -o "$mining_run/v5-mining-report"
sha256sum "$mining_run/v5-mining-report" > "$mining_run/executable.sha256"
sha256sum "$mining_src/mining_report.cpp" "$mining_src/package_record.h" \
  src/symbolic/common.cpp include/unllm/symbolic/{common,process}.h include/unllm/json.h \
  "$mining_inputs/"*.json "$mining_inputs/transfer_control/"*.json > "$mining_run/inputs.sha256"

mining_report() {
  local name file pin
  local -a args=()
  for name in "$@"; do
    file="$mining_inputs/$name.json"
    read -r pin _ < <(sha256sum "$file")
    args+=("$file" "$pin")
  done
  "$mining_run/v5-mining-report" "$mining_corpus" "$PWD" "${args[@]}"
}

mining_report two-api-pilot live-activation > "$mining_run/pilot-and-release.json"
mining_report two-api-pilot live-activation retained-readers > "$mining_run/combined.json"
mining_report two-api-pilot live-activation retained-readers two-api-pilot > "$mining_run/repeated.json"
mining_report two-api-pilot live-activation retained-readers synthetic-transfer > "$mining_run/synthetic-transfer.json"
cmp <(jq -S .cumulative "$mining_run/combined.json") <(jq -S .cumulative "$mining_run/repeated.json")
jq -e '(.duplicate_inputs | length) == 1' "$mining_run/repeated.json"
jq -e '.cumulative.reproduced_api_profiles == 2 and .cumulative.documented_fresh_task_transfers == 0 and
  .task_transfer == {status:"unmeasured",synthetic_controls_passed:0}' "$mining_run/combined.json"
jq -e '.cumulative.documented_fresh_task_transfers == 0 and
  .task_transfer == {status:"unmeasured",synthetic_controls_passed:1}' "$mining_run/synthetic-transfer.json"
jq '.batches[] | {label, counts}' "$mining_run/combined.json"
unlink "$mining_run/v5-mining-report"
printf 'Receipts saved under %s\n' "$mining_run"
```

After building, the direct invocation is
`v5-mining-report CORPUS REPO INPUT SHA256 [INPUT SHA256 ...]`.
Use just `retained-readers.json` and its SHA-256 to report that batch alone.

## Count and effort definitions

- **Completed mining jobs** are the scheduler jobs joined to the producer
  checkpoints. Their identity combines the queue phase, source and stream with
  the batch's registry and matched observation pins. The independent queue
  replay has different job IDs and contributes zero extra scheduled jobs.
  Its job records and observed machine time remain visible.
- **Candidates tested** are named test subjects with evidence. The pilot has 12
  row operations, one class and one composition sketch. Its two shared API
  profiles are a subset of the 12 rows. The retained batch has six exact
  bindings and seven attempts over its interrupted run and resume.
- **Known operations requalified** join a previously qualified capability and
  unchanged implementation to the current ordinary evidence and measured
  yield. The six retained readers had first detached qualifications and have
  their own count. **Distinct new capabilities** require a reviewed yield and
  named qualified capabilities absent from the supplied prior stage.
- **Reproduced API profiles** count the independently replayed API profiles
  with matching fingerprints, contracts, and direct and ordinary receipts.
  The two-API pilot reproduces two profiles. A checkpoint carried forward
  during the miner's resume supplies continuity evidence.
- **Documented fresh-task transfers** count distinct exact binding and fresh
  task pairs with a passing public evaluation and an ordinary execution
  receipt. With the current pilot and release receipts, task transfer is
  unmeasured and the documented count is zero.
- **Earlier operations promoted** come from the raw binding delta between the
  activation's executable snapshots. Each must match a qualified operation
  and implementation in the distinct earlier stage. The production release
  contributes its three earlier operations and zero mining jobs or new
  capabilities.
- **Machine time** keeps summed worker time and elapsed command time in their
  recorded units and scopes. The pilot shows the producer's worker totals and
  the independent repeat's measurements. The retained batch shows both the
  receipt's elapsed time and externally measured wall and CPU time. The
  retained pass records zero per-binding code edits and six hand-authored
  usual-case and refusal oracle tables. The pilot's requalified adapter is
  byte-identical to its earlier stage. Shared authoring and review time are
  unknown, represented by JSON null.

The inputs cover successful staged queues with reviewed replay evidence,
completed retained-reader resumes, verified production releases, and scoped
public task-transfer receipts. The report verifies the evidence members it
reads and uses `unllm.mining-report/2` for the split reproduction and transfer
counters. It treats reviewed novelty and qualification as evidence scoped to
those inputs, including their recorded domains and oracles.

## Public task-transfer input

Supply another `INPUT SHA256` pair with `kind` set to `task-transfer`.
Use [the synthetic descriptor](synthetic-transfer.json) and its two receipts
for the format. For a real result, Track E supplies two pinned public receipts
of evidence class `independent-evaluation`. The descriptor pins the
qualification stage and can also pin a different `execution_stage` if that
generation carries the same exact binding and implementation.

- The evaluator's receipt records the independently authored and newly
  admitted goal, the qualification and fresh goal digests, and the task
  structure attested from those goals. It cites the original qualification
  program and the ordinary execution receipt. Its passed oracle result must
  apply to the same fresh goal and executable.
- The ordinary execution receipt records bindings observed in the executed
  program, with the exact component, binding, ports, raw binding digest, and
  implementation digest. The report joins that evidence to the pinned
  catalog and the original shared API qualification evidence.
- The initial task-shape check covers typed file workflows. Each public task
  summary records the number of goal-required semantic operations in each
  output chain. Count required operations before planning and leave fixture
  values, file names, connector steps, and output labels out of the summary.
  The report compares the sorted counts, rejects the same goal or program,
  and requires at least one structural difference captured by the counts.
  Richer task shapes need a later receipt version.

The independent evaluator attests authorship, structure, execution and the
oracle outcome. The CLI checks the pins and consistency of those assertions.
Only public summaries and digests enter these receipts. Keep held inputs,
expected results and oracle contents in the evaluator's evidence space.
The supplied synthetic checksum-to-minimum control exercises receipt
validation and contributes zero documented transfers.
