# Hard end-user C++ requests

This benchmark measures whether the production pipeline can deliver more capable programs and where it needs its hosted edit. The 100 requests and expected outputs were frozen before the first submission. Codex authored both. Ten different workflows each contribute ten requests. Tasks include stateful alerts, FIFO reconciliation, dependency cycles, XML decoding, ZIP inspection, directory traversal, and interval overlap. The cohort covers command-line tools that work on local files.

Each job receives one English request through the integrated runner. The normal hosted interpreter and its configured fallbacks are enabled. Package discovery, deterministic selection, emission, compilation, and the optional hosted edit run normally. The pinned USB bundle is release-101. No package installs or catalog promotions are made during the benchmark. Request order interleaves the ten domains. Three jobs may be active, with a seven-minute wall-clock limit per request including provider waits. A timed-out job is recorded at its last stage and is inconclusive about what a longer run might deliver.

The editor can see failures on three development inputs: ordinary data, a changed subset or order, and an empty source. Two further inputs, an independently authored transfer example and one sparse case drawn from it, are tested only after the pipeline exits, including when a compiled candidate was withheld. The evaluator uses an independent SQLite oracle over the fixture records and creates native inputs in the requested format. Generated executables run under Bubblewrap with isolated networking and read-only input. Tabular output is compared row by row, JSON after parsing. All output files for one input must agree. Finite examples do not prove general correctness.

A verified delivery requires explicit acceptance by the runner and passing both withheld checks. A withheld result can still have five passing fixtures if the runner records uncovered requirements. A wrong delivery is an accepted artifact failing a withheld check. A first build, compiler correction, package reuse and hosted edit are recorded separately. Missing model usage data are blank. Observed token counts include failed generations with usage records and preserve cache and reasoning fields separately. These measurements contain no direct-generation control.

To replay with the documented corpus setup, run from this directory:

```sh
(cd experiments/boilerplate/stress/end-user-100 && sha256sum --check freeze-native.sha256)
bundle="$CORPUS_ROOT/experiments/boilerplate-B32-FObAiR/release-101"
pin=$(sha256sum "$bundle/SHA256SUMS" | cut -d" " -f1)
build/native/brick-hard-benchmark run "$CORPUS_ROOT/experiments/end-user-100-replay" --catalog "$bundle" --digest "$pin"
build/native/brick-hard-benchmark report "$CORPUS_ROOT/experiments/end-user-100-replay" "$CORPUS_ROOT/experiments/end-user-100-report"
```

[Exact requests](REQUESTS.md) · [Frozen expected outputs](gold.json) · [Results](RESULTS.md)

All 100 ordinary fixtures require at least one nonempty output. On that fixture a stub creating empty files scored 0/100. A separate C++ implementation of H001 passed 5/5; flipping its quantity comparison passed only the empty fixture, 1/5. Ten requests require two destinations. H071 intentionally exercises a previously demonstrated URI reversal; the 100 requests are a development benchmark, with some familiar behaviors.

During the first wave OpenCode began returning HTTP 429 with an explicit cooldown of about ten hours. Remaining jobs use a benchmark-local transport shim which remembers each model's expiry and proceeds to the next configured fallback. A cooldown skip sends no inference request and is counted separately from submitted attempts. The shim never reuses generated text. The three jobs in flight when the supervisor switched were adopted from their existing directories, without resubmission; a null process exit code on an adopted job means its original supervisor exited before recording that number. The pipeline verdict and behavioral checks are read from the same original run.

The original raw run is in `$CORPUS_ROOT/experiments/end-user-100-20261123`. Each case contains the exact English, runner verdict, generated source, per-attempt provider logs and fixture results. After generating the ledger, `build/native/brick-hard-benchmark audit "$CORPUS_ROOT/experiments/end-user-100-20261123" NEW_OUTPUT_DIR` executes every retained binary again against the frozen inputs and checks the new verdicts against the receipts. [Binary hashes and replay verdicts](replay.json)

For a controlled grounded-report replay use `build/native/brick-hard-benchmark grounded NEW_DIR --catalog BUNDLE --digest EXPECTED_SHA256 --mode production --case H079`. The driver disables editing, records the effective flags and checks the runner's actual configuration. Historical `legacy` and `grounded` modes accept the recorded feature configuration. Use a fresh external directory. Reopening a pinned native run reuses completed receipts and adopts an interrupted job's saved files. A still-running job retains its lock. No prompt is submitted twice on resume.
