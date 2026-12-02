# V5 native harness inventory

The November 27 **Automated Testing and Experimental Evaluation Harness** supplement is active during V5. Its supplied copy has SHA-256 `4ae557855c8e0d0a9855ca14d8b989b959cd93d7426e90aa06e7b1f9b6ea65c5`. The separate **Research directions and experimental techniques** document has SHA-256 `14cec3c27f83cf19a09c17681460f73d3e9a92fe40921078cfc793d704fd5482`. Reassess its proposals against the verified builder and corpus after V5. The master plan, including its existing H gates and self-maintenance protocol, governs both checkouts. The separately referenced C++ architecture supplement was unavailable when this inventory began. The current repository language policy applies.

## Initial T0 candidates

These are existing native entries inspected at main parent `b3a1dc7` and miner `5f3bf54`. Public fixture expectations stay with their existing checkers. Earlier independent evaluation receipts retain their original scope.

| Candidate ID | Existing native entry | Oracle and input | Gate and adapter |
|---|---|---|---|
| `main.goal_citations` | CTest `v5_application_goal_citations`, `v5-goal-citation-checks` | Pinned [`goal_citations.json`](../experiments/boilerplate/stress/v5/goal_citations.json) tests quote positions and refusal. Checker holds the expected result outside the child input and gives each call 5 s. | H5a component, `reusable_native` |
| `main.typed_prefix` | `v5-assembly-trial --configuration-trial PACKAGE PIN NEW_DIR` | Existing staged manifest and [`h3_configuration_cases.json`](../experiments/boilerplate/stress/v5/h3_configuration_cases.json). Two typed values, ten file outcomes and three parameter refusals. [Baseline](evidence/v5-h3/typed-configuration.json) | H3a formal-goal construction, `adapter_needed` for pinned stage, scratch and receipt |
| `main.sampled_history` | `v5-monitor-trial ORACLE_PIN NEW_DIR` | Existing frozen transcript fixture. Checked 34 observations and rejected six buildable mutants. [Baseline](evidence/v5-h4/sampled-history.json) | H4 Stage 1 stateful application, `adapter_needed` for pinned oracle, scratch and receipt |
| `main.algorithm_ir` | CTest `algorithm_ir_cpp`, `algorithm_ir_tests` and `unllm_algorithm` | Expected values and rejection cases are in [`fixtures/cases.json`](../experiments/algorithm_ir/fixtures/cases.json). Verifies CLI interpretation and emitted C++. The verifier gives each subprocess 30 s. | H2b/H4c regression, `reusable_native` |
| `main.language` | CTest `first_party_source_language`, `checkout_source_language` and `unllm-language-check` | Git-scoped and physical scans detect Python source, bytecode, interpreter symlinks and embedded host invocations. | Architecture compliance, `reusable_native` for the existing Python gate |
| `miner.language` | `.build/language-check .` | Physical scan includes ignored and extensionless files. | Track A architecture compliance, `reusable_native` |
| `miner.cross_file` | `.build/project-regression` | Existing cross-file clients, invalid closures, relocation and source order controls. | H1a mining qualification, `reusable_native` |
| `miner.queue_recovery` | `.build/v5-recovery` | Existing fault injection and recovery checks with native `recovery.json`. | H1 scheduler, `adapter_needed` for its pinned inputs and durable evidence |
| `miner.capability_gap` | `.build/v5-gap-check` | Existing diagnostic and stage pin controls recorded in `controls.json`. | §3.2 feedback loop, `adapter_needed` for pins and evidence |
| `miner.xml_domain`, `miner.detached_row` | `.build/v5-xml-domain` and approved `v5-inventory` modes | Existing source and qualification scope witnesses. A detached scope never grants active catalog eligibility. | H1a/H1b, `adapter_needed` for typed inputs and existing package receipts |

The initial main fingerprint and replay logs are stored under `experiments/v5-h5b-feature-links-Asl2k4uL` on the corpus volume. `harness-main-inputs.sha256` is pinned at `8a9df30b84da999d4921c08928fde4090900d40780452d61e5bed056fbbb3755`. Goal citations and algorithm IR passed as part of the nine targeted CTests. The typed prefix replay matched the saved executables. Sampled history matched all six transcripts and all six mutant verdicts. Its source and binary digests differ from the original H4 run because the later typed dashboard uses a shared CPU and memory series. The current replay receipt is pinned at `dc40eda007153f1dee5cb7e0b9abb74745c99f8642cadd749e784caf2295c7e7`. The historical artifacts stay pinned separately.

This inventory covers the first candidates. Next inventory the protected report, dashboard, tiling-tree, guided-intake, fallback routing, revision and matched RSI receipts by actual entry point. Both the Git-scoped and physical Python gate passed. There are 70 tracked `.sh` and nine `.jq` paths at the source parent, including archives, examples and active pipeline files. Determine the ordinary entry points still using them and prioritize an active workflow port with baseline parity.

## Shared registry and receipt draft

Main and miner agreed on the initial `unllm.test-registry/1` envelope with versioned entries, reviewed native runner IDs, owner, suite, V5 obligations, pinned structured inputs, oracle scope, environment, budget and current evidence. A case can expect successful execution or an explicit refusal. The corresponding `unllm.test-receipt/1` records resolved pins, status and exit code, failure class, elapsed time and artifact digests. Fixed adapters dispatch approved native programs through bounded `Process` or the existing native miner host. They preserve CTest and the existing receipts. Arbitrary commands and candidate-supplied expectations are outside the interface. The independent evaluator keeps private cases, expected outputs and promotion authority, with commitments and aggregate results available to both repositories.

## T1 native command

The [development registry](../experiments/boilerplate/stress/v5/harness_registry.json) has five pinned entries. The native CLI uses fixed handlers for goal citations, typed prefix configuration, sampled history and the source-language scan. The negative control changes a single expected UTF-8 byte offset while leaving the request and native implementation intact. The citation checker reports a distinct assertion exit for that mismatch. The same command publishes the per-entry verdicts, child exits, resolved inputs and artifact digests in `receipt.json` and on stdout. It returns `0` on success, `1` for a nonpassing case and `2` for an infrastructure or registry failure. Use `--test ID` to run one entry.

The replay uses the existing Linux Bubblewrap route. Each entry receives a clean environment, read-only source and fixtures, a private network namespace and its own writable directory. The typed-prefix entry alone receives the explicit staged package. A wall deadline, output cap and file-size limit apply. Combined memory and process quotas, interruption recovery, and cache semantics belong to later slices.

```sh
cmake -S . -B build
cmake --build build --target v5-harness-pilot v5-test-harness-checks
ctest --test-dir build -R '^v5_test_harness_protocol$' --output-on-failure
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_registry.json \
  4b7fa556b93f19c4c82e6512b4c5ee01c48e82e0849dc5e26cd9222105f1ad16 \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE"
```

Use a new run directory on the experiment volume and the pinned `d15aee96` package. The full registry returns `1` because it includes the seeded mismatch. Both full runs passed the four development entries and reported the same `oracle_mismatch`. The replay matched the existing typed-prefix and current monitor receipts byte for byte. Nine established CTests and the new protocol CTest passed. The protocol check exercised valid and failing child verdicts, a wrong registry hash, a stale fixture, a supplied command, an unknown oracle and a reused output directory. Separate controls distinctively classified a missing stage and an expired deadline. The traced run observed no IPv4 or IPv6 socket attempts, and the environment canary reached only the harness and sandbox launchers. A disposable read-only mount rejected file creation. [Pinned receipts and scope](evidence/v5-harness/t1.json)

Brick-miner's inventory at `70ee58a` uses the shared envelope and carries seven miner-owned entries. Its T1 adapter at `49893f4` produced separate clean, expected policy refusal and infrastructure verdicts. The main pilots use public development oracles and confer no held-out acceptance or H gate credit.

## T2 construction diagnostics

The [diagnostic registry](../experiments/boilerplate/stress/v5/harness_semantic_registry.json) reuses four public tasks from the H1 feedback experiment. The native semantic builder receives the typed task. The harness independently checks the expected diagnostic against the builder's exit, pinned decision, gap identity, goal and obligation IDs, and plan artifacts. It accepts each refusal as a diagnostic test pass and records `application_delivered=false`.

| Frozen control | First failed stage | Native result |
|---|---|---|
| Count an integer sequence | Qualified provider lookup | The scoped direct lookup finished with zero candidates. |
| Measure text records through an unavailable reader | Port planning | The byte-length transform was selected. The partial plan recorded the exact reader port it could not fill. |
| Request an unrecognized measurement role | Intake | The role remains unsupported. |
| Leave the requested measurement unspecified | Intake | The builder asks which measurement to use. |

Both runs reproduced the four classifications, identity pins and artifact digests. An independent structural lookup confirmed zero direct integer-to-integer candidates on this stage. A re-pinned oracle that expected planning failure on that same request failed verification and retained the actual provider-lookup classification. A stale package pin stopped before the child ran. The traced replay recorded zero IP socket or connect attempts. The original T1 registry and ten targeted CTests passed their established controls.

The historical H1 measurement suite reproduced its complete receipt on its original package. The same suite on `d15aee96` stopped at the ports-only control because the stage adds the verified XXH32 binding as a third strings-to-integers candidate. The failure is retained. A separate replay of the unchanged positive goals and fixtures passed 12/12 file checks on `d15aee96` with both executable digests matching the original. [Pinned verdicts and controls](evidence/v5-harness/t2-semantic-refusals.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_semantic_registry.json \
  81172844005b96b94e6667627a20c2fea920bb3087d15ea459186bfea63e7de1 \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE"
```

### T2 compile-boundary diagnostic and C++ header staging

The [wrong-wire registry](../experiments/boilerplate/stress/v5/harness_compile_registry.json) pins the existing H3a measurement trial and its expected error line. The harness joins the complete byte-length plan to generated `app.cpp`, the source map and the GCC SARIF error. It checks that the four provider objects compiled, the app compiler exited `1`, and the app object, link log and executable are absent. The two valid companion programs passed 16/16 behavioral checks. The seeded arm received an `expected_refusal` verdict and delivered zero programs. A control expecting line 27 failed and still showed the actual error at line 26. A stale goal digest stopped before the trial process launched.

The first sandbox replay exposed an active dependency on `stage-headers.sh` before compilation. The assembly runner now stages the headers in C++. It uses GCC dependency discovery, the existing dependency parser and the catalog's pinned file hashes. The legacy path and the native path produced byte-identical dependency inventories, staged headers and H3 trial receipts. The default multi-file and typed-prefix receipts also reproduced. The traced harness run showed zero script or shell executions and zero IP socket attempts. The integrated legacy provider-stage caller still uses the shell helper and remains a separate migration target.

Two harness runs reproduced the verdict, mapped error and companion binaries. Raw SARIF contains run-local directory, time and compiler temporary-file fields. Both originals and the digest-bound compiler observations are preserved. The original T1 and T2 registries reproduced their verdicts, and all ten targeted CTests passed. This completes the scoped T2 diagnostic pilot across intake, provider lookup, planning, compilation and oracle mismatch. [Pinned evidence and controls](evidence/v5-harness/t2-compile-boundary.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_compile_registry.json \
  3e81b67dc185dca09107c57aa66ccb16d1e31241e93b96416cb01ed87b3ff604 \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE"
```

## T3 matched prerequisite search

The [comparison manifest](../experiments/boilerplate/stress/v5/harness_prerequisite_comparison.json) freezes the original H2b catalog, public goals, shortlist, planner rules, search caps, file oracle and archived decisions. `unllm-harness compare` runs the full qualified pool and prerequisite widening in that order for each goal and depth. Both arms use the same binaries, goal, exclusion, depth and budget. The runner verifies the effective parameters in each decision and records per-arm outcomes and artifact digests. The planner receives the goal and, where applicable, the initial shortlist. The harness uses the file oracle separately to check each compiled program.

| Result across six matched pairs | Full pool | Prerequisite widening |
|---|---:|---:|
| Verified deliveries | 4 | 4 |
| Scoped first-occurrence refusals | 2 | 2 |
| File checks passed | 40 | 40 |
| Concrete probe batches | 555 | 31 |
| Backward provider trials | 0 | 190 |

Both replays matched all 12 archived decisions and the selected executable digests. Each pair had the same set of certified paths. The fixed-shortlist control replaced only the widening strategy and lost all four verified deliveries. The harness returned a failure and recorded four protected regressions. A separate control changed one public file expectation. Both planners reproduced their archived decisions and both file verifications failed. The harness gave that comparison zero deliveries and a failure status. A stale goal digest stopped before either planner launched. [Pinned comparison and controls](evidence/v5-harness/t3-prerequisite-comparison.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness compare experiments/boilerplate/stress/v5/harness_prerequisite_comparison.json \
  e40ade4016b7cdca928c962c1b0f7d8bafdff5117f4a02d2e6c899e99799e87d \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE" --fixtures "$FROZEN_H2B_DIRECTORY"
```

This replay covers the original six primary pairs and their archived file oracle. The original structural profiler and bounded path verifier remain separate archived evidence. Concrete probes and backward trials are separate work measures. The fixed execution order and shared host do not establish a wall-clock speedup.

### T3 transactional comparison history

The comparison now reserves each arm in a per-run SQLite journal, under the same single-writer lock used by the H3 build jobs. It syncs the arm receipt and its hashed artifacts before committing the result. The `--resume` form uses the same run directory and command inputs. It checks the original experiment, catalog and projection, planner rules, fixture bytes, recorded tools and declared module flags. It rechecks committed receipts and artifact bytes before reuse. An interrupted attempt keeps its original directory and receives a separate attempt number for the replay. Completed failed outcomes keep their original exit status on readback.

The live SIGTERM control stopped the candidate after the first reference arm committed. It returned `4` and recorded one cancelled attempt. Resume reused that completed reference, issued one fresh attempt for the cancelled arm, and reproduced all 12 clean decisions and 80 file results. The full resumed journal contained 13 attempts. A separate one-pair SIGKILL control left the active lease in the journal. Resume marked it interrupted, kept the original reference receipt and completed at three attempts total. Both observed planner wrappers exited.

A changed artifact, changed comparison budget, changed executable digest and second writer were refused. Removing the public receipt from the completed clean run let the harness rebuild it byte for byte from SQLite. The traced readback launched no planner and retained the original 12 attempt records. SQLite integrity checks passed for the clean, cancelled and hard-stop journals. All 11 targeted CTests and the protected H3 compiler-cancellation replay passed. [Pinned recovery evidence](evidence/v5-harness/t3-comparison-recovery.json)

To resume, append `--resume` to the original comparison command with its original `RUN_DIR`. Each replayed arm runs under the configured per-arm budget. This slice covers the registered environment and the initialized comparison journal.

### T3 change-based test selection

Append `--changed-from FULL_GIT_COMMIT` to the normal T1 command to select development tests against that commit. The harness compares pinned registry entries, maps changes to the registered citation, typed-prefix and sampled-history fixtures, and always runs the source-language check and known negative control. A change outside the map or a changed test roster runs the whole supplied registry. A missing pinned input selects its test so the ordinary runner records the infrastructure failure. The receipt records the base commit, registry digest, changed paths and a reason for each case.

| Matched run | Full registry | Selected run | Nonpassing cases in both |
|---|---:|---:|---|
| Original inputs | 5 | 2 | Existing wrong-offset control |
| Wrong-offset fixture assigned to the protected citation entry | 5 | 3 | Existing wrong-offset control and the protected citation entry |

Each executed verdict matched its counterpart in the full run, including the checker exit and resolved input digests. The full seeded run changed one protected verdict. The two successful construction tests retained their observed behavior and executable hashes. A synthetic base with different citation fixture bytes selected the citation checker. Using a base that predates the selector as an unmapped source change ran all five cases. Omitting the catalog recorded an infrastructure failure before the typed-prefix child started. A symbolic Git revision was refused. All 11 targeted CTests passed. [Matched runs and control pins](evidence/v5-harness/t3-change-selection.json)

The injected regression changed the oracle fixture assigned to a test. The binary, catalog, toolchain and host were shared between selected and full runs. The selector covers this checkout and registry, with tool existence and declared input preflight. Use a full run for changes to toolchain, host or dependencies outside Git, and for promotion. Skipped tests receive no passing verdict. The next slice is T4. Reuse the independent sequence verifier to register a bounded seeded generator and verify that replay catches a behavior-changing mutant.

## T4 seeded sequence oracle

The [sequence registry](../experiments/boilerplate/stress/v5/harness_sequence_registry.json) uses the existing sequence verifier, native provider planner and file sandbox. Its [configuration](../experiments/boilerplate/stress/v5/harness_sequence_cases.json) pins `bounded-ascii-duplicates/1`, the `first-occurrence/1` oracle, seed 173 and 24 generated cases. The generator uses `std::mt19937` with explicit integer modulus and six fixed boundary cases. It exercises the existing ASCII line-list domain, including empty inputs, empty records, whitespace, case and both size bounds. The independent oracle derives each surviving record by searching its earlier input positions. The planner receives the qualified binding. Each executable receives only its input file and an output path. The harness keeps the expected and observed arrays in the verifier receipt.

| Check | Result |
|---|---:|
| Emitted program, seed 173 | 30/30 pass |
| Adjacent-only mutant on the six fixed boundaries | 6/6 match the oracle |
| Adjacent-only mutant on 24 seed-173 cases | 22 mismatches |
| Emitted program, seed 991 | 30/30 pass |
| Adjacent-only mutant on 24 seed-991 cases | 24 mismatches |

One emitted call changed from global first-occurrence filtering to filtering consecutive duplicates. Both programs compiled through the same path. The verifier reduced the first seeded failure by deleting records. The smallest witness under single-record deletion was `["", "_", ""]`, which should produce `["", "_"]`. The direct run and both registered runs produced byte-identical generated inputs and verifier receipts with the same executable hashes. Changing the seed changed the generated inputs and preserved both executable hashes. A one-case seed containing only a singleton left the mutant undetected and returned the verification-failure exit. A stale fixture pin and a count above 64 were refused before reserving an output directory. [Receipts, mutation and source pins](evidence/v5-harness/t4-sequence-generation.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_sequence_registry.json \
  7152bc76a8d97c910fd2334f9d1324699e7ae8251fb8fa792921f76839c7021d \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE"
```

This is public development evidence for one qualified transform and one compiled mutant. The legacy sequence verifier reproduced its archived summary with 12 transfers, 132 rejected substitutions and eight evidence controls. The T1 registry reproduced all five verdicts and its program hashes. Ten of 11 targeted CTests passed. `native_grounding` timed out in ACE. A matched CTest rerun on the pre-T4 checkout timed out on the same `known_reordered_coordination` request as the current checkout, using the same executable, input fixture and grammar bytes. The direct pre-T4 run passed and the direct current run timed out on another request. The logs retain the timing variation. Next, register a second oracle on the same input family to check sort order and record multiplicity independently.

### T4 sorting order and record counts

The [sorting registry](../experiments/boilerplate/stress/v5/harness_sort_registry.json) reuses the sequence generator, file sandbox and counterexample reduction. Both cases use the original 30 ASCII line-list inputs and the qualified `sort_lines` provider. The verifier checks adjacent output order and compares input and output record counts independently. The emitted provider uses `std::stable_sort`. The oracle checks the file output with `std::is_sorted` and a frequency map.

| Compiled program | Order mismatches | Multiplicity mismatches |
|---|---:|---:|
| Emitted sorter | 0/30 | 0/30 |
| Reverse the sorted output | 25/30 | 0/30 |
| Remove duplicates after sorting | 0/30 | 25/30 |

Each change affects one emitted call. The smallest witnesses under single-record deletion were `['p/x.txt', '!']` for order and `['same', 'same']` for multiplicity. The direct run and two registered runs reproduced both verifier receipts byte for byte. Both cases used the same emitted reference binary. An independent `LC_ALL=C sort` comparison matched all 120 reference and mutant outputs. The previous first-occurrence verifier receipt reproduced byte for byte through both entry points. An unsupported oracle and fixture pairing and an unsupported oracle and mutation pairing were rejected before launch. Ten targeted CTests passed. [Pinned evidence](evidence/v5-harness/t4-sort-oracle.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_sort_registry.json \
  d76fb7833f7e2132059fa04c77d093fc31110c8f027fcd0fb3323b96b4ec2313 \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_STAGE_PACKAGE"
```

This measures ascending byte order and record multiplicity on the bounded ASCII file domain. Next, begin T5 by registering the existing offscreen Qt dashboard's metric-routing and shutdown checks.

## T5 offscreen Qt dashboard

The [dashboard registry](../experiments/boilerplate/stress/v5/harness_dashboard_registry.json) runs the existing H4 trial with its pinned typed goal and two scripted traces. The trial builds the ordinary simulated dashboard and five compiled controls. The outer harness reads all 12 raw observations, compares each with the frozen oracle, and checks the reported mutation witnesses against those comparisons. It binds each trace to its input file and each program to its build manifest and source hashes.

The first replay stopped at the simulation deadline. Fontconfig lacked a configuration and writable cache inside the Qt sandbox. The emitted binary and input matched the archived copies. Running that same binary and input with an explicit font configuration and a private cache reproduced the archived output byte for byte. The registered trial pins that configuration and retains the read-only system font directory and private cache in the sandbox.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_dashboard_registry.json \
  12102e1063b3efe9218b229ee87fd13ca8bb9aa42678cf9ade124917a2426425 \
  "$NEW_RUN_DIRECTORY"
```

The populated trace delivered seven timer callbacks, displayed both graphs in their declared units and stopped with five reads per source. Closing before the first tick left both graphs empty and both read counts at zero. Both traces ended with the timer stopped and no post-close callback. The five compiled defects covered metric routing, unit labels, plot updates, invalid samples and timer shutdown. The direct replay and both registry runs matched the archived receipt, all 12 raw observations, and all six programs and manifests byte for byte. Stale goal, oracle and font configuration pins were each refused before launch. All 11 targeted CTests passed. [Pinned evidence](evidence/v5-harness/t5-offscreen-dashboard.json)

This pilot uses real Qt widgets with simulated readings. The next T5 test registers the existing Linux dashboard's live procfs probe and its frozen and missing-input controls.

### T5 Linux procfs dashboard

The [Linux registry](../experiments/boilerplate/stress/v5/harness_linux_dashboard_registry.json) runs the H4 CPU and memory dashboard trial through the same Qt offscreen sandbox. The harness verifies the external capture's manifest and six file hashes before launch and mounts only the pinned files. It applies the existing procfs oracle to the raw widget observations and binds the results to the executable and source manifest.

| Input | CPU points | Memory points | Rendered graphs |
|---|---:|---:|---|
| Live procfs | 3 | 4 | CPU and memory |
| Frozen counters and memory | 0 | 4 | Memory |
| Frozen counters, absent memory | 0 | 0 | Neither |

Every frozen memory point was `4030357504` bytes, independently reproduced from the captured `MemTotal` and `MemAvailable` fields. The live CPU series skipped its warm-up poll. Every probe retained the same four reads per source across window close, with the timer stopped and no post-close callback. The file-open trace distinguished the actual procfs records from the frozen files and recorded four `ENOENT` results for the missing memory file.

Three registered runs reproduced the archived summary, build manifest and executable. The raw timestamps and live values were checked under their own rules. The simulated dashboard and offline NVIDIA query-double receipts also matched their archives. Missing capture, altered `meminfo` and an unexpected file in a re-pinned manifest were refused before launching the trial. All 11 targeted CTests passed. [Pinned evidence](evidence/v5-harness/t5-linux-dashboard.json)

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_linux_dashboard_registry.json \
  f83e5b17c8b171436ae65995e340caa57706cd7d8f8f554e00bd5ec84e2c1b67 \
  "$NEW_RUN_DIRECTORY" --fixtures "$PINNED_PROCFS_CAPTURE"
```

Use `experiments/v5-h4-linux-metrics-IrFhGeYJ/capture` under the corpus root for `PINNED_PROCFS_CAPTURE`. This exercises genuine Linux telemetry through offscreen widgets. Next, register the H4 NVIDIA query-double and live-device probes with explicit hardware availability.

### T5 NVIDIA dashboard

The harness has separate registrations for the [frozen query-double run](../experiments/boilerplate/stress/v5/harness_nvidia_dashboard_registry.json) and the [live-device run](../experiments/boilerplate/stress/v5/harness_nvidia_live_registry.json). Both verify the raw Qt observations with the existing H4 oracle and bind the program to its sources. The frozen runner supplies only its compiled query double in the dashboard sandbox's private `/usr/bin`. The live runner verifies the captured vendor tool and resolves the captured UUID through the kernel inventory. It mounts read-only sysfs, the NVIDIA control node and the selected device node. A probe exposing the two device nodes alone failed to initialize NVML. Adding sysfs made the same query succeed.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_nvidia_dashboard_registry.json \
  4fa682d5fcac67a27b08ada459044e656d70e7aca06e3662a6bad50d9eceb9b1 \
  "$NEW_FROZEN_DIRECTORY" --fixtures "$PINNED_PROCFS_CAPTURE"
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_nvidia_live_registry.json \
  b4a7faf6a0a1324a65b890f46be9582cbcbd136edb3d6e5bb95760995318fcdf \
  "$NEW_LIVE_DIRECTORY" --fixtures "$PINNED_NVIDIA_CAPTURE"
```

Use the previously pinned procfs capture for the frozen arm and `experiments/v5-h4-nvidia-temperature-Audxe94T/capture` under the corpus root for the live arm. An absent pinned device produces `environment_unavailable` with zero passes. A changed vendor tool digest produces an infrastructure failure before launch.

Two frozen runs matched the archived receipt and executable. The seven scripted responses covered valid readings, unavailable and invalid data, and a failed query. A missing selection made no temperature request. Closing during a slow query stopped it before completion while CPU sampling was still progressing. The oracle caught both compiled defects, the dropped GPU plot update and the abandoned query. The live run plotted all three graphs and recorded seven valid GPU readings. Its eighth request was in flight at close. Shutdown cleared it with the request and completion counts unchanged. The targeted Linux dashboard receipt matched its archive, and all 11 targeted CTests passed. [Pinned evidence](evidence/v5-harness/t5-nvidia-dashboard.json)

The display checks ran through Qt offscreen. The live readings came from the selected physical device. Next, begin T6 by mapping V5 milestone exit criteria to their verified tests and explicit evidence gaps.

## T6 acceptance map

The first [acceptance map](V5_ACCEPTANCE_MAP.json) indexed Section 8's 18 H gates, five integration checkpoints, the eight capability levels and the bounded causal RSI result. It pinned the plan text, both reviewed source revisions and 45 evidence files. Its 52 criteria record the required behavior, measured scope and remaining action where applicable. The map preserves the distinction between public development controls, independent scoring and inventory evidence. The [T8 update](#t8-acceptance-reconciliation) added four evidence files.

| Gate | Evidence and open work at the first T6 snapshot |
|---|---|
| H1b | All 105 active legacy bindings are accounted for in the pinned migration review. Nine have regular staged evidence and 39 have current-parent detached evidence. The review leaves 57 pending qualifications, projection review and catalog activation. |
| H2 and H4 | Held-out fixed-goal composition and scoped dashboard behavior passed their independent suites. Broader planner transfer and the complementary application gate remain visible. |
| H5 | Fixed-goal native controls passed. Calibrated fresh-English first-submission yield and comparable runtime model cost remain open. |
| H6 | The paired promotion and post-expansion maintenance comparisons await an eligible expanded catalog. |

The audit matched all 32 IDs to the amended plan and the RSI section, verified each of the 45 pins and checked every evidence cross-reference. The source-language and native harness protocol CTests passed. Criterion states apply to the recorded scope and retain the original scored failures.

### T6 acceptance status

```sh
cmake --build build --target unllm-harness
build/native/unllm-harness status --plan V5 --corpus "$CORPUS_MOUNT"
build/native/unllm-harness status --plan V5 --corpus "$CORPUS_MOUNT" --gate H1b --format markdown
```

Use the mount containing `unllm/` for `CORPUS_MOUNT`. The command uses the checkout's acceptance map, emits JSON by default, and hashes the plan and the evidence referenced by the selected gates. A supplied `--map FILE SHA256` also verifies the map's own pin. Every report includes the map digest, reviewed revisions, recorded and effective assessment for each criterion, and any follow-up work recorded for it.

Exit `0` means the audited plan and evidence bytes match their pins. Recorded failures and open work can appear in a successful audit. Exit `1` flags a changed artifact. Exit `2` flags unavailable evidence or a refused command. Stale and unavailable evidence affect the criteria that cite it. Missing or stale plan text affects every selected criterion.

Two full runs verified the plan and all 45 evidence pins and produced identical output for all 52 criteria. An altered copy of the active-binding receipt marked H1b's assessments stale. Omitting the corpus made the same evidence unavailable and preserved H5's recorded maintenance failure. H2's scoped audit verified its three checkout evidence files without the corpus. All 13 targeted CTests passed. [Pinned evidence](evidence/v5-harness/t6-acceptance-status.json)

## T7 causal RSI evidence audit

The [registry](../experiments/boilerplate/stress/v5/harness_rsi_registry.json) connects the archived maintenance run to the sealed evaluator's seven public receipts. It verifies all three archived builder sets, the source bundles and first submission, all 1,149 catalog pins, and the scorer, suite, compiler and runtime identities across the downstream arms. The audit joins the original and independent maintenance traces and checks the protected retests and seeded defect verdicts. It records the Codex scaffold separately from the five-line diff emitted by unllm.

```sh
cmake --build build --target unllm-harness
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_rsi_registry.json \
  5e3a53091bc66db596f7493b2f357de948316f74f42a54ae0bd8bac2515e6ff3 \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

`CORPUS_MOUNT` is the mount containing `unllm/`. This command audits the archived evidence in process and emits `audit.json` within the ordinary case receipt. The sealed evaluator retains the private inputs and owns fresh scoring.

The archived ablation and inherited parent each verified zero of four fresh tasks. The candidate verified all four and passed all 44 held observations, including 16 expected overflow outcomes. All 16 previously verified programs and 138 held observations were preserved. The public maintenance trace shows why the ablation emitted no patch and why the inherited builder did. Repeated audits matched byte for byte. The command refused a missing corpus, changed score, changed builder binary and a symlink substituted for the candidate's score. All 13 targeted CTests passed. [Pinned audit evidence](evidence/v5-harness/t7-rsi-evidence-audit.json)

### T7 public maintenance replay

The [replay registry](../experiments/boilerplate/stress/v5/harness_rsi_replay_registry.json) runs the ordinary archived CLI in three fresh Bubblewrap sandboxes. It audits the frozen evidence first, verifies the current toolchain against the archived pins, and checks the newly recorded digests of the four shared libraries and sandbox tools. A local Git clone supplies each exact detached base. The runner checks mount permissions and the private network namespace before launching the CLI. Source, catalog, builder and the four library files are read-only. Each arm writes to its own output directory.

```sh
cmake --build build --target unllm-harness
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_rsi_replay_registry.json \
  dd4749f73e2d6a1d7713ec5834bc2413a38f657dc5e93993ab59ff3167ba5fd6 \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

Use the original corpus mount for this archive because the compiled CLI embeds the symbolic worker's resource path. The runner takes ONNX Runtime from the existing CMake configuration and cvc5 from the checkout's existing dependency tree. The earlier evidence-audit command can read the archived results without those replay dependencies.

| Public arm | Replay result |
|---|---|
| Ablation | Donor search exhausted after 2,047 visits. Zero patches. |
| Inherited | Passed three public donor checks and reproduced the archived five-line patch byte for byte. |
| Incorrect donor observation | Rejected the single changed expected value and emitted zero patches. |

All three arms reported zero model calls. The stable summaries and patch matched across the replays. The initial traced setup showed Git querying loopback DNS for its inferred reflog identity. A fixed sandbox identity removed those requests. The final trace contained no IPv4 or IPv6 socket calls. A stale Poly library pin was refused before checkout preparation. All 13 targeted CTests passed. The downstream score remains the independently evaluated archived result. [Pinned replay evidence](evidence/v5-harness/t7-rsi-public-replay.json)

## T8 source-to-construction handoff

The [handoff registry](../experiments/boilerplate/stress/v5/harness_miner_handoff_registry.json) checks the miner's staged `line_xxh32` binding against its source, extraction and qualification records. It verifies the cached Arch archive and four installed member hashes against the miner's signed-source record. The contract binds that archive to the generated header and exact runtime binding. The registry consumes the miner's standalone result, seven ordinary file checks and provider-removal control. The miner's native verifier accepted the same 1,221-file package.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_miner_handoff_registry.json \
  1b44910049ef9dae9d0d82cb2f05b85f24a47be289d31302775c390b4611b77a \
  "$NEW_RUN_DIRECTORY" --package "$PINNED_MINER_PACKAGE"
```

Use `experiments/brick-miner/v5-queue-XXhWsRsj/stage/package` under the corpus's `unllm/` root. The stage supplies the existing typed planner. The planner receives the input and output requirements from the frozen task. The harness reads the selected binding, emitted component and `libxxhash` link declaration, then checks the raw input and output of each execution against the main-side fixture. Two reruns passed all five cases with identical summaries and reproduced the historical executable digest. The exact same typed task on the predecessor stage stopped at `unsupported_semantics` before emission. A changed extraction receipt and a mismatched component identity were both refused before launch. All 13 targeted CTests passed. [Pinned evidence](evidence/v5-harness/t8-miner-xxh32-handoff.json)

The archived miner checkpoints for extraction and standalone qualification record 2.51 CPU seconds and 3.05 summed wall seconds, with zero downloaded bytes. These timings cover one local requalification. The main-side replay stayed on the staged package throughout.

### T8 interrupted queue and clean catalog comparison

The [recovery registry](../experiments/boilerplate/stress/v5/harness_miner_recovery_registry.json) binds the archived interruption receipt to both immutable SQLite ledgers and the package hashes recorded by their publication checkpoints. The main harness rechecks every completed checkpoint tree and the release receipts for 29 programs. The clean ledger has 18 committed attempts. The interrupted ledger has 19 attempts for the same 18 jobs. Only `extract-composition` retried, and its second attempt committed.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_miner_recovery_registry.json \
  e8a556f704e966caf84478f423e3a866c1a08dd40779dda7779a1e2db853d87b \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

This replay uses the existing Tantivy reference library and the pinned Soufflé tools. Each archived catalog contains 1,221 pinned files, with 1,212 byte-identical between them. Only the acquisition receipt and Tantivy metadata or segment files differed. The harness opens private copies of the indexes because the reader opens a lock file. Both archived stages remain read-only.

The top result agreed for all seven frozen lexical queries, and a fresh Soufflé run agreed on all five derived relations. The ordinary SQLite planner selected `line_xxh32` in both catalogs. The compiled programs had the same digest and passed five public checks each. Separate runs through the source-to-construction handoff confirmed the raw inputs and outputs. The paired run's comparison receipts reproduced byte for byte. A stale queue pin was refused before launch, and an altered checkpoint payload stopped before construction. All 13 targeted CTests passed. [Pinned comparison evidence](evidence/v5-harness/t8-queue-recovery-parity.json)

The timings cover completed workers in these archived runs. The interrupted attempt's cost is unavailable. The two archives use the same recorded configuration and local cached sources.

### T8 bounded incremental enrichment

The [projection comparison registry](../experiments/boilerplate/stress/v5/harness_miner_projection_delta_registry.json) uses the reviewed `nonempty_lines` addition. One miner stage qualifies ten row providers. The successor qualifies those ten and x14 with the same executable bundle. The clean arm creates both SQLite databases from the reviewed successor's schema and rows. The incremental arm derives primary-key changesets with the installed SQLite tool and applies them to private copies of the parent databases. Both arms regenerate the facts from SQLite, run Soufflé, and build an index with the pinned Tantivy indexer. This measures projection maintenance after qualification, with both source stages mounted read-only.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_miner_projection_delta_registry.json \
  83ebc2bd4a8e22147a5a14287d7733fa4996914aa31c2d7a63ffa4c7ef4dddb8 \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

The runner uses the existing Tantivy tools and SQLite session support. The SQLite schema and logical rows matched the reviewed successor in both arms. All nine exported fact files matched their pins. Both arms reproduced five deduced relations and the top titles on 12 frozen queries, including `nonempty_lines` for “whitespace”. The changesets totalled 10,107 bytes. Reapplying each changeset to the updated destination was refused and preserved the verified rows. A stale target manifest and a pair with no enrichment were refused. The earlier queue-recovery receipt reproduced byte for byte. All 13 targeted CTests passed. [Pinned comparison evidence](evidence/v5-harness/t8-incremental-projection.json)

Four measured pairs alternated the arm order. Generating and applying the two SQLite changesets took 18–38 ms versus 14–23 ms for clean reloads. The clean SQLite arm was faster in each pair when changeset generation was included. Summed wall time for all measured phases ranged from 80–177 ms incremental and 156–167 ms clean. Both arms used full Tantivy and Soufflé regeneration. The small pilot establishes parity and gives no consistent overall speed advantage for the incremental path.

### T8 projection comparison for added implementation bytes

The [implementation additions registry](../experiments/boilerplate/stress/v5/harness_miner_implementation_delta_registry.json) supplies the reviewed parent and target pins for the historical XXH32 handoff. The comparator derives one new runtime binding and header from the packages. It joins them to the signed-package registry entry, extraction evidence and stored qualification. The five retained row contracts and one class have refreshed provenance or suite pins with preserved implementations, claims, port meanings and qualification results.

SQLite changesets reproduce the target rows in both run orders. Fresh Tantivy and Soufflé runs match seven lexical results and five relations. Stale pins, reversed packages and a crossed extraction archive hash refuse before projection output. The existing enrichment test still passes. The T8 handoff independently reproduces five file checks and the historical executable. The historical replay earns zero growth credit. [Receipt and replay](evidence/v5-harness/t8-implementation-additions.json)

### T8 dependency-driven Soufflé projection

The same registered comparison derives the transitive fact dependencies of each output from the staged rule program. Each reused result must match its previous output digest as well as its rule slice and input fact digests. The incremental worker runs a program containing only the rules and inputs needed by invalidated outputs. The supported stage dialect uses flat positive rules, primitive declarations and default file I/O. Unsupported statements refuse before the worker slices them.

Both arm orders for the historical XXH32 pair reproduced all five pinned output files byte for byte. The worker reused `TestedMethod` and recomputed four outputs. Two of the four still produced their old rows. An unchanged replay reused all five and launched no Soufflé process. A changed cached `MeasuredOutput` digest triggered a one-output rebuild. On the two measured runs the incremental Datalog phase took 28.5–29.0 ms, the clean phase 32.9–33.8 ms, and dependency setup 0.7–1.9 ms. Fact export and the Tantivy rebuild remained full in both arms. [Pinned measurements and replay](evidence/v5-harness/t8-incremental-souffle.json)

### T8 projection comparison for a reviewed local batch

The registered comparison validates the parent, embedded selection and qualification on the historical H6 pair. It derives two distinct capabilities and three raw additions, including one uncounted connector. Both arm orders match the reviewed SQLite rows and views, 13 compatibility searches and 25 exact document lookups, and all five Soufflé outputs. The H6 checker independently reproduces the sealed target's category memberships and exclusions. A crossed parent refuses before projection. [Batch pins and replay](evidence/v5-harness/t8-reviewed-local-batch.json)

The follow-up builds the category pack in both arms for the reader-only and pair stages and queries each generated index. Both run orders match 118 and 121 row memberships respectively, with four class memberships and zero excluded hits per target. Incremental SQLite applies a shard changeset. All eight category Tantivy builds are full builds. The reader-only index transplanted onto the pair's databases fails live lookup, and the previous T8 controls pass. [Arm assets, receipts and stale control](evidence/v5-harness/t8-arm-category-search.json)

The pickup command admits finalized packages from one pinned producer directory and derives the T8 targets from the receipt and manifest. The reader and pair each launch one comparison and match their earlier stable verdicts. The pair receipt waits for the final package rename. Restart, a crossed receipt and a crossed member list each launch zero comparisons. [Pinned policy, ledger and replay](evidence/v5-harness/t8-reviewed-stage-pickup.json)

On Miner's mixed root, pickup reported 3,131 direct names and seven reviewed stage names. The scan applies the 256-candidate limit to those reviewed names and keeps the policy wall deadline. It matched the prior reader and pair verdicts in two launches. Making a genuine historical rebuild visible in the read-only namespace added one comparison. Restart reused all three verdicts, and a crossed receipt launched none. Two older packages were refused for missing current compatibility coverage. The 257-candidate control stopped before launching a comparison. [Mixed-root replay and process counts](evidence/v5-harness/t8-mixed-root-pickup.json)

An optional pickup policy runs the native file-goal worker after a verified projection. The package path and digest come from the arrival, and the approved public goal is identical for both packages. The reader-only stage produced the checked missing-counter receipt without compiling. The pair selected the qualified JSON int64 reader, counter and writer and matched the frozen executable and all 13 behavior scores. Process traces show one native CLI launch per admitted arrival and zero for restart and the crossed receipt. This historical development replay carries zero growth or transfer credit. [Policy, delivery receipts and replay](evidence/v5-harness/t8-application-arrival.json)

Pickup now reports the common-parent union of visible, reverified arrivals. The reader, pair and two rebuilds retain four manifest proofs in both arrival orders. Their union contains two qualified capability IDs and three exact raw bindings, including one uncounted connector. Summing per-stage capability deltas would give seven. Restart and crossed controls launched zero projection or application jobs. The crossed proof, two older coverage refusals and the unfinished arrival contributed nothing. The separate application record contains one checked miss and three 13-case passes per order. New qualifications and live admissions were zero. [Union, per-stage evidence and replay](evidence/v5-harness/t8-staged-capability-union.json)

The follow-up replaces the historical 257-name refusal with resumable pages of at most 256 candidate visits. Each pass reports directory enumeration and sweep coverage separately. The 262-name backlog grew to 263 behind the saved cursor. Pickup finished that tail with partial coverage, picked up the previously unfinished stage on the next sweep, and matched the five-name control. Four genuine stages launched once each. Subsequent passes visited 256 and seven candidates with zero projection or application launches. Crossed and unfinished results contributed nothing. [Backlog, checkpoint and process evidence](evidence/v5-harness/t8-backlog-resume.json)

The optional `--max-pages` budget drives the same pages within one command and preserves disposition counts through a restart. The stable 262-name sweep visited 256 and six candidates and reached the final genuine package in the second page. The complete result retained one first-page refusal and 257 waiting stages even though the tail exited 0. A one-page budget stopped with partial coverage. Resume visited only the six remaining candidates and launched only the final package's projection and application work. Both completed unions matched the sealed control. A separate restart launched zero jobs. [Sweep reports, checkpoint and replay](evidence/v5-harness/t8-bounded-sweep.json)

### H3a joined dependency ledger

The x16 prefix trial ties the reproduced text-measures extraction to the same contract in clean and incremental projections. SQLite reports the same contract hash, Tantivy returns `prefixed_lines` for “beginning”, and Soufflé reports the tested transform. The configured emitter reads the corresponding canonical row. Its source map, staged implementation and transitive header hashes match the compiler dependency scan for `step_1.o` and the resulting executable.

The unchanged build reused emission and four objects. The rule edit regenerated the emission ledger, reused all four objects and matched a strict-rule clean build. Five file checks passed in each arm. Two fresh extraction attempts per source variant refused the exact changed member, with separate witnesses for the implementation and transitive header. Revised extraction, index and compilation remain open pending an admitted isolated successor. [Joined ledger, refusal controls and replay](evidence/v5-h3/dependency-ledger-join.json)

### T8 qualification throughput and batch coverage

The [batch registry](../experiments/boilerplate/stress/v5/harness_miner_batch_registry.json) audits the larger reviewed stage that includes `prefixed_lines`. It checks the 1,225 package pins against the stage checkpoint, reconciles all 18 committed jobs and verifies the release records for 55 program digests. The native miner verifier independently returned the same admitted set.

```sh
cmake --build build --target v5-harness-pilot
build/native/unllm-harness run experiments/boilerplate/stress/v5/harness_miner_batch_registry.json \
  83bef3596e04b32afd64348be3216d2ace21ce7e24981fe9298c2d23b0d2f14d \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

The runner joined all 12 row capabilities to their exact executable bindings and both semantic ports in SQLite. It also checked the class declaration and method/value-type rows for `u84`. The 13 actual Tantivy top hits covered the admitted entries, and fresh Soufflé evaluation matched all 12 tested transforms and six class method/type pairs. The binding report records `threshold_keys` as the qualified binding for the `threshold_entries` capability. Two private controls recomputed the database, package and ledger pins after changing the x16 output unit and appending a NUL-delimited suffix to the x19 output role, respectively. The audit rejected both altered rows. Repeated audit receipts were byte-identical, the earlier recovery receipt reproduced and all 13 targeted CTests passed. [Pinned batch evidence](evidence/v5-harness/t8-miner-batch-throughput.json)

The archived workers used 98.01 CPU seconds and 104.12 summed wall seconds, with zero downloaded bytes. That is 7.35 admitted row bindings per CPU minute for this local batch. Ordinary integration used 79.05 CPU seconds. The class is counted separately, and the record covers completed worker jobs with human time unmeasured. The comparison uses an isolated staged catalog.

### T8 acceptance reconciliation

The [acceptance map](V5_ACCEPTANCE_MAP.json) now pins the four T8 receipts. All four underlying evidence manifests and their recorded files verified. The latest frozen miner inventory has the same 105 exact active binding revisions and production manifest as the previous audit. Ten additional bindings have detached qualifications, bringing the totals to nine regular staged, 49 current-parent detached and 47 pending. Main verified all 49 detached manifest pins and joined the nine regular active rows to their exact contract hashes in the T8 batch.

The full status audit reproduced byte for byte across 32 gates, 52 criteria and 49 evidence pins. H1b accounting is satisfied and enrichment remains pending review. H1b activation is blocked. H6 has staged throughput and projection cost evidence, so its scaling criterion is pending review. Its promotion and maintenance comparisons still await an eligible promoted generation. A stale T8 batch pin affected H1b enrichment and H6 scale while preserving the other scoped assessments. All 13 targeted CTests passed. [Pinned audit evidence](evidence/v5-harness/t8-acceptance-status.json)

### T8 private catalog publication and rollback

The native trial checks the 1,225 pins in the reviewed package, then replaces the `active` symlink by a same-directory rename under a writer lock. It creates the only writable catalog pointer inside a fresh experiment directory. The ordinary integrated runner loads that pointer through its default `CORPUS_ROOT` lookup and records the resolved executable bundle. H010 uses the archived interpretation. The replay uses local BGE and UDPipe, with zero runtime generative model calls.

```sh
cmake --build build --target v5-catalog-publication-trial
build/native/v5-catalog-publication-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/catalog_publication_fixture.json "$BGE_DIR" "$NEW_RUN_DIRECTORY"
```

The output directory must be new and immediately below the corpus `unllm/experiments` directory. The trial uses the configured local BGE model and runtime, the checkout's archived UDPipe model and the pinned corpus replay assets. It records executable hashes before releasing the six disposable program files across two runs.

H010 passed all three development and two historical withheld fixtures on the baseline, activated candidate and restored baseline in both runs. The selected bricks, generated source and all five output files matched across arms. Rollback restored the baseline executable hash. The candidate embedded its own library search path and the two linked catalog libraries had matching content hashes. A reader saw both valid targets across the rename. A writer killed before the rename left the baseline selected, and a retry completed from that state. The wrong stage digest, detached manifest and stale predecessor were refused. All 14 targeted CTests passed, including provider composition. [Pinned trial evidence](evidence/v5-harness/t8-private-catalog-publication.json)

The production pointer still matches its pinned baseline. The rehearsal exercises the executable bundle selected by the legacy runner. [Snapshot follow-up](#t8-structured-lookup-and-assembly-from-one-snapshot)

### T8 structured lookup and assembly from one snapshot

In snapshot mode, the private pointer selects a reviewed package directory. A single pointer read captures the package and executable bundle identities for the request. The structured resolver takes the captured package and manifest pin. The unchanged integrated runner takes the captured bundle through its existing catalog override. The raw legacy generation has no structured view and still runs the ordinary replay. The final argument enables this experiment. Omitting it replays the original publication trial.

```sh
cmake --build build --target v5-catalog-publication-trial
build/native/v5-catalog-publication-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/catalog_publication_fixture.json "$BGE_DIR" "$NEW_RUN_DIRECTORY" \
  experiments/boilerplate/stress/v5/catalog_snapshot_fixture.json
```

The activated snapshot selected `line_xxh32` and ran the emitted program on five checksum fixtures, including embedded NUL and empty input. H010 passed its five protected checks on the before, activated, restored and in-flight arms. After rollback, the captured candidate still produced the same checksum and H010 results. Fresh requests saw the restored legacy bundle and the structured route reported `view_unavailable`. A control supplied an earlier package with the same executable bundle digest and a different SQLite projection. With the selected manifest pin, the native builder refused it before creating a build directory.

Two final trials reproduced the receipts byte for byte, and the original publication receipt still reproduced. All 14 targeted CTests passed. The production catalog stayed on its pinned baseline. [Pinned snapshot evidence](evidence/v5-harness/t8-catalog-snapshot.json)

### T8 protected B63 reports across catalog generations

The report fixture pins seven archived request and interpretation pairs. Three B63 ranking cases exercise distinct primary and tie citation spans. H079 and H054 exercise the URI and ZIP readers. The studio ranking interpretation and the historical invented URI field exercise pre-build refusals. Both arms use the same ordinary runner, B63 defaults and independent executable checkers. SQLite supplies the report oracle, and both held checks run after acceptance. The experiment uses fixed responses, with networking and the editor disabled.

```sh
cmake --build build --target v5-catalog-publication-trial
build/native/v5-catalog-publication-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/catalog_publication_fixture.json "$BGE_DIR" "$NEW_RUN_DIRECTORY" \
  experiments/boilerplate/stress/v5/catalog_b63_cases.json
```

Both generations delivered five programs, passed all 25 fixture checks, and refused two cases before compilation. The five delivered sources, output files, rank spans and reader layouts matched across generations. The baseline also reproduced all five archived executable hashes. The two refusals had matching provider-planning diagnostics. The studio test lacked a cited predicate literal. The URI reader rejected `scheme_lower`, which the historical run had accepted into a candidate that failed its checks.

The second paired run reproduced the receipt byte for byte. The earlier catalog snapshot receipt reproduced, and all 15 targeted CTests passed. The original private pointer was restored and the live production pointer kept its pin. [Pinned report replay evidence](evidence/v5-harness/t8-b63-catalog-replay.json)

### T8 two qualified bindings on component x09

The trial joins the detached `read_lines` evidence and regular staged `sort_lines` evidence to the same pinned executable catalog. The reader connects a file path to byte records, and the sorter orders those records. Each has its own contract, logical binding key and raw binding digest. They share one implementation header.

```sh
cmake --build build --target v5-binding-admission-trial
build/native/v5-binding-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_admission_cases.json "$NEW_RUN_DIRECTORY"
```

The component-keyed V1 table rejected a second x09 contract. A private copy of the miner's existing binding-keyed SQLite table held both rows. The installed SQLite CLI read back both bindings and contract pins. The consumer refused a query that used the sorter's input port for the reader. It also refused a separately re-pinned database that assigned the sorter's contract to the reader, a stale reader manifest pin and a reviewed stage from the wrong parent.

Both exact rows reached the ordinary planner, which emitted `read_lines → sort_lines → write_lines`. The writer was a legacy connector. The generated program passed five independent development fixtures covering empty input, duplicate records, an unterminated tail, BOM, CR, NUL and invalid UTF-8. Missing input preserved both tested destination states. Removing either qualified row left its sibling queryable. Reader removal left the typed file-to-records gap, and sorter removal left the requested sort without a chain. No complete program was emitted for either removal.

Two runs matched the projection pin, source and executable digests, and receipt bytes. All 15 targeted CTests passed. The production catalog kept its pin. The binding-level admission is currently demonstrated in private SQLite. [Pinned admission evidence](evidence/v5-harness/t8-x09-binding-admission.json)

### T8 binding identities across SQLite, Tantivy and Soufflé

The trial uses the previous admission receipt and the two selectively reduced SQLite copies. It indexes the two pinned contract descriptions with the existing Tantivy reference tools. The search reader verifies the returned document and passage against the shard, then checks the logical binding, raw binding and contract digests. Soufflé joins the binding, ports and qualification on the logical binding key.

```sh
cmake --build build --target v5-binding-projection-trial
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_projection_cases.json "$NEW_RUN_DIRECTORY"
```

The trial deliberately assigned different passage and document IDs. This exposed a shared checker that read passage IDs as document IDs. The checker now uses the API that returns both and verifies their association. Tantivy returned the reader for “separated”, the sorter for “bytewise” and both for “strings”. The exact Soufflé join returned the same two identities. The component-keyed control also generated two false routes, `read_lines` receiving an existing string sequence and `sort_lines` receiving a file path.

Removing either SQLite row removed only that binding from both readers. Rebuilding the lexical shard and recomputing the Soufflé output with the sorter's contract assigned to the reader caused both consumers to reject the result. Both verified receipts matched byte for byte. The earlier admission, queue recovery, batch and clean/incremental projection observations reproduced. All 15 targeted CTests passed. These are private projections of two bindings and the production catalog kept its pin. [Pinned projection evidence](evidence/v5-harness/t8-x09-projection-parity.json)

### T8 three qualified bindings on component x09

The writer trial joins the detached `write_lines` contract to the same parent and checks its SQLite identity, source header, nine direct cases and eight ordinary integration cases. It admits `read_lines`, `sort_lines` and `write_lines` to the private view. The ordinary planner receives only the three selected rows in this run.

```sh
cmake --build build --target v5-binding-admission-trial v5-binding-projection-trial
build/native/v5-binding-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_admission_cases.json "$NEW_RUN_DIRECTORY" \
  experiments/boilerplate/stress/v5/binding_writer_cases.json
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_writer_projection_cases.json "$NEW_PROJECTION_DIRECTORY"
```

The projection command uses the retained admission receipt and its individually pinned reduced databases. Each directory argument must be new and directly below the corpus `unllm/experiments` directory.

The compiler produced the same source and executable as the earlier run with a legacy writer. All five byte fixtures passed with both absent and existing destinations. Missing input preserved both destination states. A destination directory retained its original member on writer failure. Exact removal left two sibling bindings visible in SQLite, Tantivy and Soufflé. The ordinary planner returned a file-to-records gap without the reader, no sort chain without the sorter, and a records-to-file gap without the writer. No removal produced a complete plan.

The three exact contracts agreed across all projections. A component-keyed join produced six false port pairings. Both readers rejected a rebuilt projection that assigned the sorter contract to the writer. A stale writer manifest and a qualification from a different reviewed parent were refused before planning. The repeated three-binding receipts and the earlier two-binding and queue-recovery receipts matched byte for byte. All 15 targeted CTests passed. The production catalog kept its pin. [Pinned writer evidence](evidence/v5-harness/t8-x09-qualified-writer.json)

### T8 same-effect reversal bindings on component x10

The regular flat reversal and detached nested reversal share x10, the `reverse_order` effect and the C++ callable. Their raw binding IDs, typed ports and contract digests differ. The private catalog admits both together. The ordinary planner receives both along with the pinned file connectors for the requested format.

```sh
cmake --build build --target v5-binding-admission-trial v5-binding-projection-trial
build/native/v5-binding-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_reversal_cases.json "$NEW_RUN_DIRECTORY"
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_reversal_projection_cases.json "$NEW_PROJECTION_DIRECTORY"
```

The text program selected `reverse_order` on strings and passed three byte fixtures. The JSON program selected `reverse_groups` on layers and passed four fixtures, including a reversal that preserves the order within groups and strings containing NUL. Removing either binding left its sibling queryable and reproduced the sibling's emitted source. The affected route returned a partial plan with two type gaps and produced no executable.

SQLite and Tantivy preserved both full identities. Soufflé resolved the shared effect by the exact input and output ports. Each engine kept only the correct sibling after removal, and the consumers refused a borrowed contract digest. Both trial receipts and the earlier three-binding x09 receipts reproduced byte for byte. All 15 targeted tests passed. [Pinned reversal evidence](evidence/v5-harness/t8-x10-same-effect.json)

### T8 matched intake for registry-driven qualification

The public path goals freeze expected Linux filename stem and extension behavior before scoring a registry-driven batch. The examples cover hidden files, multiple dots, a trailing dot and slash, repeated records, empty inputs and literal backslashes. The two bindings are retained code from the approved path header. They are public development cases and carry no unseen-transfer or new-capability credit.

```sh
cmake --build build --target v5-compose-lines v5-sequence-profile
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"
pin=d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_stems_goal.json" "$RUN/stems" --depth 1 --budget 64
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_extensions_goal.json" "$RUN/extensions" --depth 1 --budget 64
jq '{family:"unllm.ascii-lines/1",inputs:[.examples[].input]}' \
  "$cases/batch_path_stems_goal.json" > "$RUN/raw-inputs.json"
LC_ALL=C build/native/v5-sequence-profile "$pkg" "$pin" "$RUN/raw-inputs.json" "$RUN/raw"
```

The old qualified route tried six candidates per goal, returned `no_match_within_scope` twice and emitted no deliverable. Both decisions reproduced byte for byte. The raw binding profile found both intended rows in the same bundle. Ordinary emission and two sandboxed runs of each of the three inputs matched the expected results for each binding. This locates the baseline loss at qualification visibility for these bounded goals. The archived batch audit, clean/recovered checksum and x10 reversal controls passed again. [Baseline and pins](evidence/v5-harness/t8-batch-intake-baseline.json)

For the matched comparison, freeze the producer revision, parent, source registry, worker configuration, candidate population and acquisition budget before scoring. Reconcile every enumerated member to an exact binding revision and a disposition with evidence. Check that rejected and pending bindings remain ineligible. Feed the qualified projection through the same fixed-goal search, planner and compiler with the same settings and verify the selected binding, emitted program and outputs. Remove the exact candidate and replay the target and its sibling. If a different verified binding still solves the goal, record the alternative. Repeat the stage after interruption or from a clean run and check that each verified binding and its projected behavior agree. Preserve the x10 and checksum controls. The path fixtures cover the public pilot. Independent transfer requires additional eligible members and oracle inputs withheld until the worker and scoring protocol are pinned, with no per-member implementation changes.

Record discovered, eligible, qualified, rejected and pending counts, retained-backfill and distinct newly acquired yield, per-member receipts, first-build outcomes and exceptions. Keep automated CPU and elapsed time, memory, disk and downloads separate from human setup, authoring and review time. Use an unavailable value for unmeasured effort. Keep the active catalog pinned throughout. These baseline observations leave batch throughput and independent transfer open.

### T8 detached admission for two path transforms

The two frozen stages qualify `x26/basenames` and `x29/parent_paths`. The admission trial joins each stage to the same reviewed parent and checks the exact raw row, header, canonical contract, test evidence and SQLite identity. It copies the verified rows into one private projection. The ordinary planner receives both admitted choices and the pinned plain-text connectors.

```sh
cmake --build build --target v5-binding-admission-trial
build/native/v5-binding-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/binding_path_control_cases.json "$NEW_RUN_DIRECTORY"
```

Both generated programs passed three independent byte fixtures, including lexical dot segments, a bare name and repeated records. The bare name has an empty parent in the tested Linux scope. Removing either transform produced an unresolved outcome while the other retained its exact plan and generated source. The two runs reproduced the same receipt. A stale manifest and a fully pinned stage for the wrong binding were refused before creating the private projection. Both x09 controls and the x10 reversal control reproduced their original receipts. [Pinned evidence](evidence/v5-harness/t8-detached-path-controls.json)

This trial supplied a fixed outcome to the planner. The batch comparison below gives its own frozen examples to qualified search.

### T8 fixed-goal search with the registry-driven path batch

Fold the two sealed path stages into a private candidate view with an explicit overlay pin. The search command joins their exact binding records to the reviewed parent and the pinned SQLite rows. It then uses the same behavioral search, port planner and compiler as the parent arm. The overlay lists both stage pins. The goal receives examples and carries no selected transform.

```sh
cmake --build build --target v5-compose-lines
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"
pin=d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63
overlay=042788ee823344b2c55ad0bf7e58007234fe16ab0bda535f2558e27b6b493d9d
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_stems_goal.json" "$RUN/stems" --depth 1 --budget 64 \
  --detached "$cases/detached_path_batch.json" --detached-sha "$overlay" --corpus "$CORPUS_MOUNT"
```

The parent reproduced both refusals and the overlay delivered both goals on the first build. The clean and resumed stages produced identical programs and six public plus six private observations per arm. Removing either binding made its goal unresolved while the other remained eligible. A stale overlay pin, duplicate binding, rejected result and pending binding were refused before probing. Both earlier path and reversal receipts reproduced. All 15 targeted CTests passed. [Matched evidence](evidence/v5-harness/t8-miner-path-search.json)

The miner inventoried ten retained bindings. Four had evidence, two qualified through the shared worker and four remain pending. One seeded rejection exercised the failure path. The resumed commands took 42.705 seconds excluding build, with 17.662 summed worker CPU seconds. The evidence leaves human setup and review time unavailable. This batch added no distinct acquired capability. The two public bindings test shared qualification and integration. Transfer to a member withheld until the worker is frozen remains open.

### T8 path-batch projection agreement

The projection trial reopens both sealed miner stages and joins their canonical contracts to the planner receipt and to the private SQLite rows. It builds an actual Tantivy index from the contract descriptions and evaluates the same two effect-and-port requests in Soufflé in every arm. The admission fixture takes its checks from the frozen path goals and its stage identities from the batch overlay.

```sh
cmake --build build --target v5-binding-projection-trial
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/detached_path_projection_cases.json "$NEW_RUN_DIRECTORY"
```

The three projections reported two exact identities together and one after each exact removal. The retained row kept its effect, ports and contract digest in both removal arms. Each reader rejected a sibling's contract digest attached to the correct binding key. The SQLite negative used recomputed file and receipt pins, so the refusal reached identity validation. A stale receipt pin also failed. Both runs reproduced the projection receipt and the earlier x09 and x10 receipts reproduced byte for byte. The production manifest retained its pin. [Projection evidence](evidence/v5-harness/t8-miner-path-projection.json)

### T8 ordinary intake for an acquisition-fed qualification

The shared miner worker requalified an existing adapter for `std::reverse`. Main rechecked all parent and detached manifest members and joined the extraction receipt to the pinned adapter bytes. The active catalog's ordinary planner returned `Unknown observable outcome: reverse_record_bytes`. The regular staged catalog and the same catalog with the detached qualification each built the frozen byte-reversal goal on the first attempt. The overlay recorded the qualification as additional evidence for the existing raw binding. The candidate pool, emitted C++ and executable matched byte for byte. [Acquisition-fed evidence](evidence/v5-harness/t8-acquired-intake.json)

```sh
cmake --build build --target v5-compose-lines
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XX2UYv4y/stage/package"
pin=320f4495d86882a7b331753bd31d35eea92893bfd0782121f49a132ab0ca899f
printf '%s\n' '{"output_type":"application/json","preferred_writer":"write_texts","max_writer_attempts":1}' > "$RUN/delivery.json"
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/acquired_byte_reversal_goal.json" "$RUN/overlay" --depth 1 --budget 64 \
  --delivery "$RUN/delivery.json" --detached "$cases/acquired_byte_reversal_overlay.json" \
  --detached-sha 1784daf5091dd7e3b4e712c6a936d4b9119da516a1eb5eb5b10df7681c9365b9 --corpus "$CORPUS_MOUNT"
```

Each staged arm passed three public checks and six held checks, including embedded NUL and missing-input destination preservation. Exact removal produced no matching program. Repeating the same overlay stage was refused and ordinary replay reproduced both frozen path decisions. The miner's clean retry reproduced the sealed qualification and the seeded identity-oracle refusal. A changed extraction symbol left the binding explicitly pending. The batch recorded one acquired adapter requalified and zero distinct new capabilities. Its startup and resume took 25.156 seconds excluding build. Human setup and review time remain unmeasured.

### T8 frozen normalization baseline

The frozen goal covers Linux lexical normalization on ASCII path records. The public examples distinguish empty paths, repeated separators, parent traversal, absolute root boundaries, retained trailing slashes and literal backslashes. The four additional evaluator cases remain in the private oracle and were withheld from qualified search.

```sh
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"
pin=d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_normalization_goal.json" "$RUN/parent" --depth 1 --budget 64
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_normalization_goal.json" "$RUN/path-overlay" --depth 1 --budget 64 \
  --detached "$cases/detached_path_batch.json" \
  --detached-sha 042788ee823344b2c55ad0bf7e58007234fe16ab0bda535f2558e27b6b493d9d --corpus "$CORPUS_MOUNT"
```

Qualified search tried six parent candidates and eight with the path overlay. Both returned `no_match_within_scope` with no program. The overlay result reproduced byte for byte. The raw planner built `x30/normalize_paths` from the same pinned bundle and passed all three public and four private checks twice. Each of the other eleven raw sequence providers differed on at least one private check. These results locate the baseline gap at qualified coverage for this goal. Five targeted tests passed. [Frozen evidence](evidence/v5-harness/t8-normalization-baseline.json)

### T8 shared qualification before staging

The archive auditor verifies the historical and shared worker checkpoints, durable program verdicts, resource records and catalog pins. The shared run connects its direct test to integration and staging through the committed dependency chain. The ordinary integration receipt names the exact binding and hashes the shared direct receipt that was also published in the catalog.

```sh
cmake --build build --target v5-miner-recovery-check
cases=experiments/boilerplate/stress/v5
build/native/v5-miner-recovery-check "$CORPUS_MOUNT" \
  "$cases/acquisition_worker_baseline.json" --archive "$RUN/baseline"
build/native/v5-miner-recovery-check "$CORPUS_MOUNT" \
  "$cases/acquisition_worker_shared.json" --archive "$RUN/shared"
```

Both runs preserved the extraction and executable bundle. The shared worker reproduced all six previous ordinary plain-text checks and added ten JSON checks. Its direct client passed five cases twice and rejected the independently compiled identity variant. Both catalogs built byte-identical programs on the frozen goal and passed three public and six held checks per arm. The archived batch control and five targeted tests passed. [Verified comparison](evidence/v5-harness/t8-acquisition-worker-comparison.json)

The archived direct test used 1.232 CPU seconds in the dedicated worker and 1.367 seconds in the shared worker. The whole integration job used 79.408 and 90.406 CPU seconds, respectively. It covers other bindings as well. The new worker ran a larger check set, so these are observed costs at each verification scope. Human setup and review time remain unmeasured. No newly distinct capability entered the staged pair.

### T8 shared qualification receipt refusals

The miner verifier was rebuilt from its sealed source revision and ran inside a network-isolated sandbox with read-only package inputs. The sealed and historical packages passed, as did a formatting-only repack with fresh hashes. Each admitted control returned 13 capabilities. The sealed and formatting-only responses matched byte for byte.

The verifier refused the miner's archived altered JSON result and an independently edited result from the other destination state. It also refused a direct case with its observation and expected value edited together. That copy used the miner's canonical receipt hash in the matching integration reference and kept the packaged oracle intact. Removing the required shared qualification marker produced a separate refusal. File hashes agreed with each supplied manifest before verification. All three targeted tests passed. [Independent verification evidence](evidence/v5-harness/t8-shared-evidence-refusal.json)

### T8 qualified normalization replay

The matched normalization overlay adds only the sealed `x30/normalize_paths` qualification to the previous two path stages. Qualified search receives the original public goal and budget. A second arm reads the byte-identical x30 stage from the miner's clean run.

```sh
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"
pin=d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_path_normalization_goal.json" "$RUN/qualified" --depth 1 --budget 64 \
  --detached "$cases/detached_path_normalization_overlay.json" \
  --detached-sha ff5d6ff68bf1c00f9c769426494c672206cf22eadb891e0c061c80e62ec6104e --corpus "$CORPUS_MOUNT"
```

Both stages built the same program on the first attempt and passed three public and four private checks each. They reproduced the raw baseline source and executable digests. Exact removal restored the previous candidate pool and refusal. The stem and extension goals retained their previous selection, source, binary and public outputs with x30 present. All five targeted tests passed. This verifies one additional retained qualification in the shared path profile. The production pin stayed fixed. [Matched evidence](evidence/v5-harness/t8-normalization-qualified.json)

### T8 directory listing baseline and qualified replay

The frozen directory fixtures distinguish immediate regular files, immediate directories, recursive symlinks and recursive regular files. The programs receive directory roots through a read-only sandbox mount. Common checks include nested entries, hard links, dangling links, FIFOs, a symlink root, a child symlink cycle and invalid roots. The evaluator holds its additional three trees outside the planner input.

```sh
cmake -S . -B build
cmake --build build --target v5-directory-listing-trial
cases=experiments/boilerplate/stress/v5
build/native/v5-directory-listing-trial "$CORPUS_MOUNT" \
  "$cases/directory_listing_cases.json" "$BASELINE_RUN"
jq --slurpfile added "$cases/directory_listing_qualifications.json" \
  '.qualifications += $added[0]' "$cases/directory_listing_cases.json" > "$QUALIFIED_CASES"
build/native/v5-directory-listing-trial "$CORPUS_MOUNT" "$QUALIFIED_CASES" "$QUALIFIED_RUN"
```

The baseline produced all three target programs through raw emission and refused all three at qualified intake. The previously qualified recursive-file control still built. With the three sealed stages, qualified intake built all three targets and passed six checks per target, including three held cases. Qualified and raw executables and verdicts matched, and the repeated qualification receipt was byte-identical. Exact removals blocked each target and preserved nine sibling plans. A valid stage for the wrong sibling was refused before planning. All five targeted tests passed. [Matched receipts and pins](evidence/v5-harness/t8-directory-listing.json)

### T8 matched ZIP and TAR listing baseline

The listing evaluator also accepts pinned archives as read-only inputs. The frozen goal matrix has two observable outcomes across exact ZIP and TAR ports. The public fixtures contain duplicate regular members, a directory and a symlink in both formats. GNU tar and Info-ZIP record the independent stored-name witnesses. The evaluator keeps four additional archive and failure cases out of the planner input.

```sh
cmake --build build --target v5-directory-listing-trial
build/native/v5-directory-listing-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/archive_listing_cases.json "$RUN"
```

Raw emission built all four typed routes and passed 40 checks. Qualified intake built the two previously sealed ZIP routes and passed 20 checks. Both TAR goals returned no complete qualified plan. Regular-member listings kept order and duplicates and omitted the directory and symlink. All-entry listings included both. The programs accepted both tested formats on either port because the callable auto-detects the archive. The two pinned ZIPs with different stored separators both reported `a/b`; the tested TAR kept a literal backslash. The result covers pathname listing on libarchive 3.8.11. Strict container validation and payload integrity remain outside the evidence. The repeat and previous directory receipt matched byte for byte, and five targeted tests passed. [Frozen inputs and results](evidence/v5-harness/t8-archive-listing-baseline.json)

### T8 qualified archive bindings and exact removal

The combined fixture adds the two sealed TAR qualifications to the frozen ZIP and TAR baseline. Each qualification resolves to an exact binding key and its own input port, even when two rows use the same C++ callable. The prior public and held cases remain fixed.

```sh
cases=experiments/boilerplate/stress/v5
jq --slurpfile additions "$cases/archive_tar_qualifications.json" \
  '.qualifications += $additions[0]' "$cases/archive_listing_cases.json" > "$QUALIFIED_CASES"
build/native/v5-directory-listing-trial "$CORPUS_MOUNT" "$QUALIFIED_CASES" "$QUALIFIED_RUN"
```

All four qualified routes built and passed 24 public and 16 held checks. The raw and ZIP builds reproduced their prior results. Exact removal blocked each typed goal while the other three emitted the same plans. All 12 survivor comparisons matched. The evaluator refused the valid TAR qualification when it was supplied for the ZIP row with the same callable. The combined receipt reproduced byte for byte, and all five targeted tests passed. The production pin stayed fixed. [Matched evidence and removal traces](evidence/v5-harness/t8-archive-alias-qualified.json)

### T8 archive binding identity across catalog views

The projection trial reopens the four detached stages and verifies their exact binding identities against the listing receipt. It generates private SQLite, Tantivy and Soufflé views from those rows.

```sh
cmake --build build --target v5-binding-projection-trial
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/archive_alias_projection_cases.json "$RUN"
```

SQLite and Soufflé resolved the same four effect and port pairs. Tantivy returned the expected identities for archive, regular-member and ZIP queries. Each exact deletion left three identities available across all views. Joining by component alone produced four false routes. All three consumers rejected a rehashed TAR row with its ZIP sibling's contract digest. The repeat and four historical receipts matched byte for byte, and five targeted CTests passed. [Pinned projections and refusal controls](evidence/v5-harness/t8-archive-alias-projection.json)

### T8 qualified text trimming

The fixed goal gives qualified search three printable-ASCII examples. The file oracle is authored separately from the miner's fixtures and runs only after emission. The held checks cover edge whitespace, embedded NUL, retained non-ASCII whitespace, interior whitespace and a final record without a newline. Each available program is run with both an absent and an existing destination, including missing-input refusal checks.

```sh
cmake --build build --target v5-compose-lines
cases=experiments/boilerplate/stress/v5
pkg="$CORPUS_MOUNT/unllm/experiments/brick-miner/v5-queue-XXH5XMi9/stage/package"
pin=d15aee96917ff440f58f76270e3ca48575268dcfcf2bce951805c865aae3af63
printf '%s\n' '{"output_type":"application/json","preferred_writer":"write_texts","max_writer_attempts":1}' > "$RUN/delivery.json"
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_text_trim_goal.json" "$RUN/baseline" --depth 1 --budget 64 --delivery "$RUN/delivery.json"
LC_ALL=C build/native/v5-compose-lines search "$pkg" "$pin" \
  "$cases/batch_text_trim_goal.json" "$RUN/qualified" --depth 1 --budget 64 --delivery "$RUN/delivery.json" \
  --detached "$cases/detached_text_trim_overlay.json" \
  --detached-sha bc4d7cc1395a71568d9cf765a8c8f7ac2a417d25e7e9859515ac4c1184376899 --corpus "$CORPUS_MOUNT"
```

The baseline tried six candidates and exited 2 with `no_match_within_scope`. Both copies of the stage selected `read_lines → trim_lines → write_texts` and built on the first attempt. Each passed six public executions, eight held executions and two missing-input checks. The raw planner control passed the same checks and produced identical source and executable bytes with the same library order. Removing `trim_lines` restored the baseline candidate pool and refusal. Five regression tests passed. [Pinned evidence](evidence/v5-harness/t8-text-trim-intake.json)

### T8 gzip-to-trim baseline and conversion removal

The fixed structured goal requests original bytes from gzip followed by edge-whitespace trimming into a JSON array. The ordinary native planner joins `gzip_intermediate → decoded_text → trim_lines → write_texts` on the pinned catalog. The raw baseline and repeat reproduce the miner's preflight emission byte for byte. Each executable passed six public and twelve held checks across two destination states. The checks cover concatenated gzip members split inside a record, UTF-8 and embedded NUL, a damaged later member CRC, a truncated trailer and a missing input. Every failure preserved the initial destination state, and every run released the temporary decoded file.

To repeat the planner control, use the pinned catalog and the frozen goal with `brick-provider-plan ROOT WORKER CONTRACTS COMPONENTS PICKS SPEC ROUTE REQUIREMENTS`. Use the archived inputs named `contracts.json`, `picks.json`, `response.json`, `route.json` and `requirements.json` under each arm in the comparison manifest. The `without-decoder` arm excludes only `decoded_text` and produces one `decoded_bytes → strings` gap with gzip expansion, trimming and the writer still present. Removing the expander or the trim yields no chain. The comparison establishes the runtime baseline for qualifying the conversion. Its results cover decoder failures before the destination writer runs. Five regression tests passed. [Frozen cases and comparison](evidence/v5-harness/t8-gzip-trim-baseline.json)

### T8 qualified admission of the gzip conversion

The private intake validates the detached contract, raw provider row and SQLite identity before passing the conversion to the ordinary planner. It preserves the absent legacy outcome and still verifies zero callable parameters through the contract. The same-component plain reader is present as a separate binding with a different input port. Gzip expansion and the writer use pinned parent rows.

```sh
cmake --build build --target v5-conversion-admission-trial
LC_ALL=C build/native/v5-conversion-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/gzip_conversion_admission_cases.json "$RUN"
```

Both sealed stages produced the frozen plan and source. Using the baseline library order reproduced its exact executable, and each copy passed all 18 frozen file checks. Removing only `decoded_text` restored the single typed gap and kept the plain reader in the projection. Supplying the plain reader's authentic stage for the conversion was refused before planning. Five targeted tests and three historical admission and projection replays passed. [Pinned qualified replay](evidence/v5-harness/t8-gzip-conversion-admission.json)

### T8 review preflight on one isolated catalog

The miner and main checked the same `d15aee96` package. Main recomputed the row, header and binding revision hashes for all 105 active legacy bindings and joined the miner's dispositions to the live SQLite, Tantivy and Soufflé audit. The package exposes nine of those bindings, three package-only bindings and one class. The 68 detached-only and 28 pending bindings stay outside its verified lookup. The ordinary typed reader matched the approved population across all 47 port pairs, including the same-effect `threshold_keys` and `threshold_rows` distinction.

The archived `batch.json`, `delta.json` and `delta-clean.json` reproduce the projection checks through `v5-miner-recovery-check --batch` and `v5-miner-projection-delta`. The delta from `162704a6` changes the qualification of `x16/prefixed_lines`. Clean and incremental rebuilds agree, and both orders reject repeated changesets. The same candidate and its legacy parent matched all seven B63 outcomes, including 25 file checks per arm and two refusals. The private snapshot replay passed H010, the checksum transfer, mixed-projection refusal and rollback. This package is ready for bounded review. H1b's full migration and production approval remain open. [Pinned preflight](evidence/v5-harness/t8-h1b-candidate-preflight.json)

### T8 synchronized successor with retained trim

Candidate `6c6b9e36` moved `trim_lines` from detached evidence into the ordinary verified view. The embedded qualification matches the original archive byte for byte. Both registry snapshots contain the same approved source entry. The projected contract rebases its registry pin and evidence paths while preserving its claims and fingerprint. Both added semantic ports record unknown role, unit and cardinality.

Clean and incremental SQLite, Tantivy and Soufflé checks agreed. A separate clean re-stage generated a different Tantivy segment ID with the same segment contents. The only sampled ranking change was `whitespace`, which now selects `trim_lines` first. The ordinary typed reader exposes exactly 13 bindings across the full set of 47 tested port pairs. It excludes 28 pending and 67 detached-only bindings. The trim program built directly from the regular catalog and reproduced all 16 frozen file checks. The seven B63 outcomes, H010 and the checksum rollback checks also matched. A recompile reproduced both H010 executable digests and confirmed that the loader path identifies the respective package directory. Five targeted regression tests passed. [Successor evidence](evidence/v5-harness/t8-h1b-trim-successor.json)

### T8 cumulative path imports and exact verified lookup

Candidate `e8cde5df` adds `basenames`, `filename_stems`, `extensions`, `parent_paths` and `normalize_paths` to the trim successor. The batch audit verifies both registry entries and the pinned qualification for each import. It checks the complete declared provider delta under both rebuild orders. The original single-provider harness test also passes. The independent clean stage agrees after normalizing the generated Tantivy segment ID.

```sh
build/native/v5-miner-projection-delta "$CORPUS_MOUNT" "$BATCH_INPUTS" "$NEW_PROJECTION_RUN"
build/native/v5-compose-lines search "$PACKAGE" "$MANIFEST_SHA256" \
  experiments/boilerplate/stress/v5/batch_path_stems_goal.json "$NEW_BUILD_RUN" \
  --depth 1 --budget 64 --binding filename_stems
```

Exact lookup applies the nominated binding ID, typed ports and observed properties before the result limit. It is a qualified build input supplied by the experimenter. Broad lookup still refuses more than eight candidates. Exact probes of all 108 raw rows returned only the 18 admitted bindings. The five paths built on the first attempt and matched earlier executable bytes. The controls refused all five on the parent and after exact exclusion. All 15 public and 16 held file checks passed, along with the B63, H010 and checksum replays and five targeted regression tests. [Batch evidence](evidence/v5-harness/t8-h1b-path-batch.json)

### T8 cumulative directory imports through regular lookup

Candidate `61620977` adds four readers from the exact directory input port. `v5-directory-listing-trial` can now use `qualification_source: "catalog"` with a regular pinned candidate. Its reader lookup requires the exact binding, port and observed claims. The existing JSON writer supplies the destination. The fixture and held oracle are the same as in the earlier detached replay.

The candidate built all four readers and reproduced the same source, executable bytes and 24 filesystem verdicts. The parent exposed none of the four readers through regular qualified lookup. Each removal blocked its own route and preserved the other three plans. The clean stage repeated the results. All 108 exact lookups, both rebuild orders, the protected B63, H010 and checksum cases, and five targeted tests passed. The older detached directory and archive receipts reproduced byte for byte. [Cumulative directory evidence](evidence/v5-harness/t8-h1b-directory-batch.json)

### T8 opt-in archive catalog with exact binding identity

Candidate `2d98998b` adds two ZIP and two TAR bindings to a versioned qualified view. Both bindings of each component keep their original contract bytes and distinct input ports. The component-keyed compatibility lookup returns the same 22 rows across all 108 exact probes. The qualified lookup returns the four reviewed archive rows, and the lexical index contains exactly those four documents. SQLite, live Tantivy reads and fresh Soufflé deductions agree.

```sh
cmake --build build --target v5-contract-lookup v5-directory-listing-trial v5-binding-projection-trial
build/native/v5-contract-lookup "$PACKAGE" "$MANIFEST_SHA256" \
  in:application/zip strings --qualified --binding archive_files_zip postconditions invariants
build/native/v5-binding-projection-trial "$CORPUS_MOUNT" "$PROJECTION_FIXTURE" "$NEW_PROJECTION_RUN"
build/native/v5-directory-listing-trial "$CORPUS_MOUNT" "$LISTING_FIXTURE" "$NEW_LISTING_RUN" "$HELD_CASES"
```

The candidate and clean repeat reproduce all four source and binary hashes, 24 public file checks and 16 held checks from the detached controls. Each exact removal blocks its own route and preserves all three sibling plans. Wrong input ports and requests for unobserved concurrency return no candidate. Rehashed sibling-contract and registry substitutions are rejected. The independent reconstruction and the miner stages agree on the live projection results. The executable bundle and protected compatibility projections retain their previous content. The tested capability is enumerating libarchive-reported names, with content autodetection and possible spelling normalization. Staging is isolated from production. [Exact catalog receipts and fixtures](evidence/v5-harness/t8-h1b-archive-catalog.json)

### T8 cross-family exact-binding intake rehearsal

The JSON readers record the original header under `providers/`. Intake verifies that declared path and the header selected by the ordinary compiler's search order. A rehashed shadow header failed the identity check. The scheduler omits the optional raw argument list, with an empty parameter map in its contract. The ordinary planner emits it as a zero-argument binding beyond the input value.

```sh
cmake --build build --target v5-binding-admission-trial v5-binding-projection-trial
build/native/v5-binding-admission-trial "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/qualified_cross_family_cases.json "$NEW_BASELINE_RUN"
build/native/v5-binding-admission-trial "$REHEARSAL_MOUNT" "$DELIVERY_FIXTURE" "$NEW_DELIVERY_RUN"
build/native/v5-binding-projection-trial "$REHEARSAL_MOUNT" "$PROJECTION_FIXTURE" "$NEW_PROJECTION_RUN"
```

The detached baseline and private lookup rehearsal built the same four programs. They passed 17 file checks each, including cycle and missing-dependency refusals that preserved the destination. Seven exact omissions blocked the corresponding programs. The most complex route crosses all three ports in `named_sets → schedule → reverse_groups`, then serializes the reversed waves. Eight binding identities agreed across SQLite, Tantivy and Soufflé in the rehearsal. The archive and gzip controls also passed. [Rehearsal receipts](evidence/v5-harness/t8-h1b-cross-family-consumer.json)

### T8 staged JSON and prerequisite batch

Candidate `91639372` adds `named_sets`, `object_keys`, `schedule` and the layers specialization `reverse_groups` through the existing opt-in view. All eight exact bindings agree across SQLite, live Tantivy and fresh Soufflé. The candidate and clean restage reproduce the same four programs and all 17 file checks from the detached baseline. Seven exact omissions prevent delivery. The archive replays reproduce all 40 file checks and the four removal controls.

Across all 108 raw binding probes, the compatibility lookup returns the same 22 results. The active ledger moves exactly four bindings from detached evidence to qualified lookup. The stage exposes 27 of 105 active bindings across both views and records 50 as detached and 28 as pending. The string writer and named-set conversion alias retain their existing scoped evidence. The restarted staging run reproduced the non-index file pins and all eight live projection results. All seven B63 outcomes and private H010 and checksum rollback checks passed. [Staged batch evidence](evidence/v5-harness/t8-h1b-cross-family-stage.json)

### T8 typed XPath reader preflight

The preflight joins the four detached reader contracts to the ordinary planner's `xpath: text` parameter and the installed pugixml 1.16 library. The miner's review-only receipt agrees on binding identity, original selector matrices and the scoped JSON writer. The parameter-free qualified catalog excludes all four rows.

```sh
cmake --build build --target v5-xml-reader-preflight
LC_ALL=C TMPDIR="$SCRATCH" build/native/v5-xml-reader-preflight "$CORPUS_MOUNT" \
  experiments/boilerplate/stress/v5/xml_reader_preflight_cases.json "$NEW_RUN"
```

The 32 emitted programs passed 96 oracle-checked file executions, including 44 refusals that preserved the destination. The planner refused 12 missing, numeric or misnamed XPath arguments. Removing the exact reader blocked each program family. Both runs produced byte-identical receipts.

All four callables evaluated only the prefix of an XPath containing NUL even though emitted C++ passed the full string. All eight trials of a declared UTF-8 XML document with a NUL and malformed suffix after the root accepted the prefix. The same `node()` XPath returned an element path on one file and also returned unnamed text-node paths on the mixed-content file. Checking the selector's type can establish a node-set query. Establishing the element-only condition for `xml_paths` requires evidence about the selected nodes on the actual input. The scope gate must distinguish pugixml parse acceptance from any promise of full-document XML validity. [Preflight receipts](evidence/v5-harness/t8-h1b-xml-selector-preflight.json)

### T8 guarded XML delivery from an immutable snapshot

The isolated pilot checks bounded UTF-8 bytes, rejects DTDs, and uses a whole-document XML parse plus the pinned pugixml query. The XPath must be NUL-free and return a node set. The path reader also checks the kind of every selected node. The guard and emitted binary parse copies of the same captured bytes. Bubblewrap supplies the emitted binary with a read-only file made from that buffer.

The miner's clean repeat and the independent replay matched byte for byte. The pilot accepted 22 inputs and refused 39, testing both destination states in each case. After the source path was replaced with mixed-content XML, the path reader's guard refused the replacement and the binary still delivered the original accepted document from the immutable mount. Main's 24 independent validation probes and 20 delivery checks also passed. The contradictory encoding control showed why the guard checks the declared encoding even when the underlying bytes are valid UTF-8. All four readers remain review-only. [Pilot and independent receipts](evidence/v5-harness/t8-h1b-xml-snapshot-guard.json)

### T8 full remaining active inventory baseline

The clean checkout of miner commit `735996e` reconstructed the 78 remaining active rows from the pinned 105-row ledger. Fifty have detached evidence and 28 await qualification. The frozen full-remaining command refused with `Missing reviewed qualification batch` before per-binding dispatch. It staged zero rows and made zero automatic per-binding decisions. Historical authoring effort and the work needed per binding are unmeasured at this baseline.

```sh
cmake --build build --target unllm-harness v5-h1b-membership-check
registry=experiments/boilerplate/stress/v5/harness_h1b_membership_registry.json
build/native/unllm-harness run "$registry" "$(sha256sum "$registry" | cut -d ' ' -f1)" \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

The reusable membership audit reads every active row through both live lookup views. Two runs produced identical receipts, with 27 active rows visible. A rehashed receipt that falsely promoted the detached XML path reader was refused. This baseline covers active row revisions. The archived inventory, library classes and reviewed recipes need separate H1b accounting. [Baseline and harness receipts](evidence/v5-harness/t8-h1b-full-inventory-baseline.json)

### T8 ledger-driven dispatch across all remaining active rows

Main rebuilt miner commit `644a276` in a clean checkout and ran `--dispatch-active-inventory` with the exact frozen catalog, regular parent, inventory and registry pins. The runner reconstructed all 78 remaining rows and generated the staging selection. The clean replay matched every disposition, the generated registry and the normalized catalog. All 1,598 file pins verified in each of the three stages.

| Outcome | Active bindings |
| --- | ---: |
| Staged using inherited evidence | 1 |
| Automatically set aside with a recorded reason | 76 |
| Requires intervention | 1 |

`named_lists` staged with zero fresh per-binding edits. It reused a hand-authored fixture and existing qualification, so the count staged without inherited authored evidence is zero. `nested_lists` needs a verified link between the archived source receipt and its approved direct job. The run made zero binding-specific edits. The shared dispatcher, command setup and independent harness are agent work. Historical and current agent effort in hours is unmeasured. The clean build and dispatch took 30.904 and 21.357 seconds respectively.

The largest set-aside was missing qualification evidence for 28 bindings. The other 48 comprise 19 domain scopes, 10 typed parameter scopes, nine structural bindings, seven selector scopes, two aliases and one record scope. The shared harness verified all 105 active rows on the successor. Ordinary construction passed five archived cases for `named_lists`, and exact removal blocked it. All seven B63 outcomes, H010, the checksum cases and private rollback passed. Twenty-eight active rows are staged. H1b still requires qualification or documented dispositions for the remaining active and archived inventory, scoped admission paths and reviewed activation. [Dispatch, harness and protected receipts](evidence/v5-harness/t8-h1b-full-inventory-dispatch.json)

### T8 source and oracle audit for all pending active bindings

The clean build of miner commit `b73ba49` reproduced the two sealed source discovery receipts byte for byte. The native command revisited the exact 28 bindings with missing qualification evidence in the frozen 78-row cohort. Main independently matched all 28 binding revisions and checked each archived example against the original declaration and input bytes. A rehashed inventory with one row omitted was refused.

| Evidence found | Bindings |
| --- | ---: |
| Exact header bytes in a pinned source archive | 24 |
| Exact header bytes located in pinned local Git revisions only | 4 |
| Exact historical declaration and example | 17 |
| Exact approved callable, direct qualification job or reusable qualification profile in the frozen registry | 0 |

Sixteen examples supply a matching file input. The `store_text_rows` example needs the existing `read_lines` input adapter. Ten examples specify expected values and seven name assertions. Six of the expected-value examples accept a direct file input and need no arguments. These are historical test leads. Independent qualification still needs reviewed source and callable scope and a separate behavioral check. The four Git matches identify headers for `reconcile`, `inflate`, `gzip_intermediate` and `flatten_row_groups`. Their closure and callable review are pending.

```sh
# In a clean checkout of brick-miner at b73ba49
make -j6 .build/v5-inventory
miner_runs="$CORPUS_MOUNT/unllm/experiments/brick-miner"
frozen="$miner_runs/v5-h1b-full-inventory-baseline-JD2n3Ktj"
.build/v5-inventory --discover-pending-sources \
  "$miner_runs/v5-queue-XXRgVqOQ/stage/package" \
  91639372081a6a180266b0b7ca20c0df6906a96b53676bf7776fa222ec1f7cfc \
  "$miner_runs/v5-queue-XXH5XMi9/stage/package" \
  "$frozen/inventory.json" 4e8bfa2e8e8ea71bd999e7fb795360b1c42b3fa2bfa79ce2dfa0cbe7326ec4f0 \
  --source-registry "$frozen/registry.json" cba301c77a5a51e01b7ba30edcb4c48cc6d4fb16a223dd0fe80209d676bd2d48
```

The audit ran zero target callables and staged zero bindings. The shared membership harness reproduced the previous 105-row verdict on the unchanged candidate. Five native regression suites passed. Historical fixture authoring effort and current review effort are unmeasured. The next automation input is an itemized source and oracle review bundle for the 28, with the six direct value examples supplying an initial reusable qualification cohort once authorized. [Replay and independent evidence](evidence/v5-harness/t8-h1b-source-oracle-audit.json)

### T8 full pending source review and reusable file-to-sequence profile

A clean build of miner commit `46ca5d1` reproduced every file in both review bundles using the frozen inventory, registry and Git leads. The manifest pins 48 files across 28 exact binding records. Twenty-four bindings have archived source evidence and four have Git header leads. All 17 historical fixture references belong to the archived-source group and resolve to four distinct input files. The four Git headers and the three available root notices matched the original Git objects. License applicability for the Git leads remains pending.

The shared harness verifies each row against the independently checked discovery receipt. It also checks the frozen registry's actual callable scope, content-addressed materials, fixture provenance and complete package inventory. All six integrity controls failed as expected. They covered a widened source scope, an invented callable approval, a swapped callable, a removed input-adapter requirement, an omitted row and an unlisted artifact. The primary and clean-repeat harness runs produced the same readback receipt.

```sh
cmake --build build --target unllm-harness v5-h1b-source-review-check
registry=experiments/boilerplate/stress/v5/harness_h1b_source_review_registry.json
build/native/unllm-harness run "$registry" "$(sha256sum "$registry" | cut -d ' ' -f1)" \
  "$NEW_RUN_DIRECTORY" --fixtures "$CORPUS_MOUNT"
```

One parameter-free file-to-sequence profile fits six leads. Five return ordered strings and one returns signed 64-bit integers. The archived examples share one TAR and one SQLite input. Each binding still needs approved callable and runtime scope and an independent oracle that distinguishes its behavior from siblings. The direct value check can be shared across the six. Ordinary file delivery also needs the matching JSON writer, including its existing domain limits. The post-audit membership receipt is identical to the previous 105-row check. This checkpoint qualified zero bindings and did not stage or activate a catalog. Next is a matched run of the shared qualifier over approved controls from different sources. [Readback and controls](evidence/v5-harness/t8-h1b-pending-source-review.json)

### T8 shared file-to-string qualification replay

The miner's native `--replay-file-values` command selected every eligible parameter-free file-to-strings binding from candidate `6f61746d`. Five bindings represented three retained capabilities across TAR, ZIP and JSON. A clean build of miner commit `345c4fd` reproduced the receipt. Across 44 direct cases in two processes, all 31 successful values satisfied the pinned UTF-8 and per-record length conditions of `write_texts`. The 88 ordinary file checks matched archived verdicts and all five emitted program digests. Five removals blocked their own plans while preserving the other 107 raw bindings, and both same-port substitutions failed the value oracle.

Main authored separate TAR, ZIP and JSON fixtures and ran the ordinary planner and assembly path on every eligible binding. All 20 file checks passed. An independently rebuilt copy of the shared client matched all five binary digests and passed 20 fresh direct checks. Control inputs distinguished all archive members from regular files for both archive types. Missing input left the destination absent or preserved its original bytes. The unchanged staged candidate reproduced the shared membership verdict, and five native regression suites passed.

The string profile uses an existing scoped JSON writer. The qualified view has no approved file-to-integer-sequence control, so the integer lead still needs a verified numeric route. New qualifications and catalog admissions were zero. Next, test admission from the review bundles before any candidate can run. [Replay and fresh checks](evidence/v5-harness/t8-h1b-file-value-replay.json)

### T8 file-value admission before compilation

The native `--review-file-value-admission` command consumed the frozen retained review and the separate fresh source screening. It deferred all 28 retained bindings and the one fresh candidate. Main joined every disposition to the ordinary catalog's exact raw binding and independently reproduced the two missing edges for the fresh integer-count goal. The retained routes break down as follows.

| Route | Bindings | Direct archived value examples |
| --- | ---: | ---: |
| Parameter-free string sequence | 9 | 5 |
| Parameter-free integer sequence | 2 | 1 |
| Requires parameter or guard support | 6 | 4 |
| Requires a file input companion | 4 | 0 |
| Other output type | 7 | 0 |

The first retained run rejected the authentic review after rebuilding two Tantivy query helpers. The repaired gate checks the pinned catalog and cohort, exact binding identities and canonical discovery evidence before any candidate work. Git provenance is checked against the externally pinned lead file and original Git objects. The fresh path binds its gap edges to the admitted typed goal. The original full projection preflight remains available separately.

Clean checkout replay reproduced both receipts byte for byte. All 13 refusal controls passed, including rehashed fragments that invented approval, altered fixture provenance, swapped Git source or notice metadata, omitted a row, or proposed an unrelated fresh edge. Process traces for both accepted review inputs, both clean repeats and all refusal controls contained no compiler or candidate process. Shared membership and source readback matched the prior receipts. Five native regression suites passed. Every candidate remains deferred. Next, reuse the signed 64-bit JSON writer evidence in the approved measured-output controls. [Admission and execution traces](evidence/v5-harness/t8-h1b-file-value-admission.json)

### T8 signed 64-bit JSON sink controls

Main verified all 17 files in the detached `write_numbers` qualification and matched its exact raw binding, header and linked json-c runtime in both staged catalogs. Fourteen direct probes checked exact decimal bytes for both signed limits, adjacent values around the binary64 precision boundary, repetitions and empty output. Both out-of-range argument controls stopped in the native client before the writer. Directory and missing-parent refusals preserved the destination state. File-size-limit failures left partial bytes, including truncation of a pre-existing file.

The ordinary byte-length and item-count chains selected `write_numbers` and passed 40 fresh checks across the regular and successor catalogs. Both catalogs share the same executable bundle. All four builds matched their archived program and emitter hashes. Removing the integer sink left exactly an integers-to-JSON hole in both plans, and the string sink still passed a real build and run. Shared membership and five native regressions passed.

The measured-output controls start from text and establish writer reuse for the tested integer results and file effects. Arbitrary signed integers were tested directly at the writer boundary. A file-to-integer reader still needs scoped approval and its own end-to-end checks. The proposed next track is to finish the shared numeric qualification path on the approved controls before applying for review of a single integer reader. [Numeric writer evidence](evidence/v5-harness/t8-h1b-numeric-writer-controls.json)

### H1b exit review for candidate 6f61746d

The full inventory criterion in §4.5 fails for this candidate. All 1,598 package pins verified, and the shared harness reproduced the 105-row active membership receipt. The candidate projects 28 of those rows. Forty-nine have documented detached evidence and 28 have documented pending qualifications. The frozen unpacked ledger separately records 48 non-active row revisions as pending, 108 as quarantined, two non-active class revisions as quarantined and two historical template revisions as legacy-only pending review. These dispositions count as inventory evidence. The ledger's format limits leave other archive material unverified by this audit.

The supported installed `picker-library-v2` is the concrete failed join. The ledger includes its 32 catalog cards as legacy-only pending review. It has no input rows for the library's `payloads.json` and `provenance.json`. All 82 referenced payload files verified against their manifest, but the 32 ledger revisions carry empty implementation digests. For `c18`, the actual `main.cpp` digest matches the installed payload and donor records while the ledger represents the catalog description alone. The missing payload and donor joins leave exact implementation revisions unprocessed. Brick-miner owns the smallest repair, an importer for this installed library that joins catalog, payload and provenance by ID, pins bytes and donor identities, and records exact pending reasons under the same migration policy. Main can independently rerun that join and verify that the documented pending rows remain excluded from qualified lookup.

The protected audit rebuilt seven archived binaries to their exact digests. All five delivered B63 programs and H010 used `write_lines` and preserved both destination states across 12 forced short-write checks. The two B63 refusal cases stopped before emission. The protected checksum program used `write_numbers`. It reproduced its archived successful output and, under an eight-byte file limit, returned failure after leaving a partial file in both destination states. The checksum's archived checks only cover successful output. A protected route that requires preservation on write failure needs a verified atomic sink or an admission rule that refuses the non-atomic writer for that requirement.

Keep `6f61746d` isolated as a development candidate. The proposed next track is the installed-library implementation ledger so the evaluator can distinguish exact pending revisions from undiscovered source identity. The fresh source batch remains awaiting a scoped decision. [Exit audit, protected effects and handoffs](evidence/v5-harness/t8-h1b-exit-review.json)

### H1b installed picker ledger replay

A clean build of brick-miner `419e043` reproduced the candidate-bound ledger and summary byte for byte. The frozen ledger records the main checkout's absolute path, so the replay used a clean sibling checkout after the corpus-hosted clone failed its location check. Main independently recomputed all 32 picker implementation revisions, verified the three manifest joins and every one of the 82 payload files and 64 donor references across 57 distinct paths. All 32 retain explicit pending reasons for rendering, dependencies, rights scope and independent construction qualification. No picker ID appears in either qualified SQL view.

The pinned companion summary binds the outer `6f61746d` digest to the ledger and the input that pins all three installed manifests. The ledger points to the candidate's embedded executable bundle. The pinned input was refused with a different candidate. The stage itself still verifies all 1,598 member pins and the same 105-row membership receipt. Six later reader passes remain detached. The existing protected writer evidence applies to this exact generation. The text sink passed 12 preservation checks under forced short writes. The numeric checksum left partial output under both destination states, and its protected fixture asserts successful output only.

`H1b.full_inventory` still fails. The supported installed `cpp-namespace-file-pair` has an explicit pending metadata row. Its two template files and license have verified local bytes with no join to that revision in the ledger. The smallest repair is for brick-miner to extend template-package inventory to bind these files, the license and the declared upstream identity to the exact implementation revision while retaining its pending status. Main can then replay this gate. Frozen historical dispositions still apply within the recorded scan. Compressed and nonstandard historical locations outside that scope remain unverified. [Picker ledger replay and template witness](evidence/v5-harness/t8-h1b-picker-ledger-replay.json)

### H1b supported legacy coverage

The coverage check derives its scope from the integrated runner and emitter, the configured current and previous component bundles, and the installed and archived publication manifests. It reads the pinned companion ledger for `6f61746d` in the shared harness sandbox. It checks all entries at those locations and distinguishes a recorded declaration, a local asset join, an alias and an exclusion.

| Checked location | Finding on `dd611b66` |
|---|---|
| Active component bundle and the B32 release-101 archive | All eight catalog documents represented. Component, binding and class header digests agree. Both 50-card trained catalogs are exact selection subsets. |
| Installed schema-1 template catalog and B01 archive | Three metadata-only occurrences. The C++ pair appears in both locations. The B01 non-C++ template is historical. No template occurrence joins its files and license. |
| Installed picker library and B15 archive | All 32 installed joins verify. The B15 catalog and provenance are byte-identical to the installed documents. The historical metadata rows have no explicit alias join. |
| B16 converter picker | All 43 cards are recorded as metadata. The archived checksum list verifies 82 block payloads, and every card has a declared origin. No card links its payloads at that location. |
| B19 emitter library | All 11 ordered provider roles are missing. The native library file and seven implementation headers verify against its frozen manifest. The integrated assembler still uses them. |
| Arch discovery catalog | The three TSV inputs verify. This is the configured external whole-program search route, outside retained brick counts. |

The frozen ledger has 46 metadata-only occurrences and 11 missing roles in this scope. Occurrences can share implementation bytes. The common cause is discovery by a small set of catalog JSON filenames with header resolution for selected row forms and a separately added importer for the installed picker. Template and B16 asset manifests require exact joins, and the B19 line format requires a reader. The B15 alias needs a recorded relationship. Reference packs, selection-only fixtures and sealed evaluations are documented separately. Compressed and nonstandard archives and arbitrary historical override locations remain unverified. Their support cannot be inferred from the presence of a catalog-like file.

```sh
cmake --build build --target unllm-harness v5-h1b-legacy-coverage
v5=experiments/boilerplate/stress/v5
registry="$v5/harness_h1b_legacy_coverage_registry.json"
mount=/run/media/whisper/UNLLM_CORPUS
work=$(mktemp -d "$mount/unllm/experiments/v5-legacy-coverage-repeat-XXXXXXXX")
build/native/unllm-harness run "$registry" "$(sha256sum "$registry" | cut -d' ' -f1)" "$work/run" \
  --fixtures "$mount" --test main.h1b_legacy_coverage
```

Two runs reproduced the coverage receipt byte for byte. A rehashed summary for a different candidate was refused. Removing one picker payload association in a disposable ledger copy surfaced exactly one asset mismatch. To replay a repaired ledger, use a new registry revision with its snapshot directory, ledger and summary pins. The coverage check succeeding means it produced a verified inventory comparison. H1b exit remains a separate decision after the miner returns the repaired ledger. [Coverage receipt, omission list and controls](evidence/v5-harness/t8-h1b-legacy-coverage.json)

### H1b template ledger replay

The documented command from a clean brick-miner `e377a34` checkout reproduced ledger `1f028048` and its summary byte for byte. Independent readback matched the three catalog rows, five template references and three license references. It verified the two retained upstream archives, recomputed all four distinct declared derivation member hashes, and matched every local license to its upstream bytes. The installed and B01 C++ template occurrences share one exact revision. The historical non-C++ entry accounts for the other revision. All three retain explicit legacy-only pending dispositions. Neither template identity appears in the candidate's ordinary bindings, qualified tables, class view, lexical source documents or deductive facts. All 1,598 candidate pins and the 105-row membership receipt still verify.

The same harness procedure reproduced the earlier receipt on `dd611b66` and twice reproduced the new receipt on `1f028048`. Metadata-only occurrences fell from 46 to 43, exact asset occurrences rose from 32 to 35, and the 11 missing roles stayed the same. All non-template locations agree between receipts. B15's catalog and provenance match the installed picker documents byte for byte. The B19 receipt preserves the original order and hash of all 11 library rows. The reusable template check now recomputes revision identity from the declared origin and actual template and license hashes. A rehashed copy with one altered origin reported one template identity mismatch.

Coverage registry revision 2 at `61de0e4` replays `1f028048`. Revision 1 is preserved at `e21d6ab`. [Template replay evidence, before and after receipts, and remaining work](evidence/v5-harness/t8-h1b-template-ledger-replay.json)

### H1b supported legacy replay and category coverage gate

A clean brick-miner `7620296` checkout reproduced ledger `a1a4025c` and its candidate-bound summary byte for byte. The audit command above now selects registry revision 3. The checker reproduced the prior receipt, then produced two identical receipts for the repaired ledger. Metadata-only occurrences fell from 43 to zero and missing roles from 11 to zero. It joined 32 B15 aliases to the exact installed revisions, recomputed 43 B16 identities from 82 payloads and 68 donor references, and checked all 11 B19 roles in order against seven pinned headers. Earlier picker and template joins were identical. All 86 B15/B16/B19 occurrences are explicitly legacy-only pending and their IDs are absent from compatibility provider, qualified binding and class SQL views. A repinned wrong B15 target, changed B16 origin and displaced B19 role each surfaced the specific mismatch. The audit covers the frozen supported locations. Support for other historical layouts remains unverified.

The first unmet H1b criterion is synchronized category coverage. A read-only comparison of `contracts.json` and the exact records in `qualified-bindings.json` found 22 compatibility rows and nine opt-in rows, covering 28 distinct row capabilities. `coverage.json` enumerates 22 and is byte-identical to the compatibility-only parent copy. The six missing primary-family entries are `archive_files`, `archive_members`, `named_lists`, `named_sets`, `object_keys` and `parallel_layers`. The exact reader returns `x01/named_lists`. Its pinned contract assigns `files_storage`, and the candidate's SQLite `facet` table has no `x01` rows. The duplicate `reverse_order` capability agrees on family and counts once. This is a mismatch in this isolated generation's coverage, regardless of the new ledger's correct pending exclusions.

All 1,598 candidate pins and the existing dispatch evidence manifest verify. The exact-candidate receipts retain all seven B63 outcomes and five checks each for H010 and the in-flight checksum through private rollback. The separate checksum write-failure controls observed partial output, which remains outside the protected success fixture. Keep `6f61746d` isolated. Brick-miner can regenerate family coverage and exact-binding facets from both validated contract views in a successor. Main can then check distinct-capability counts, family and facet parity, excluded legacy identities, protected delivery and private rollback on that exact pin. [Supported legacy replay, coverage witness and handoff](evidence/v5-harness/t8-h1b-supported-legacy-replay.json)

### H1b independent category readback

The native checker derives family and facet membership independently from both pinned qualified contract views. It compares the published sets, the legacy and exact-binding SQLite tables, and actual exact lookup for every raw binding. A valid receipt can record a failed gate. The original registry at `855797b` runs `6f61746d` and exits with a verification failure. Two runs reproduced the six missing capability IDs and all 15 missing `x01/named_lists` facets. The checked-in registry now runs the category discovery stage below.

```sh
cmake --build build --target unllm-harness v5-h1b-category-check
registry=experiments/boilerplate/stress/v5/harness_h1b_category_registry.json
mount=/run/media/whisper/UNLLM_CORPUS
work=$(mktemp -d "$mount/unllm/experiments/v5-category-readback-XXXXXXXX")
build/native/unllm-harness run "$registry" "$(sha256sum "$registry" | cut -d' ' -f1)" "$work/run" \
  --fixtures "$mount" --test main.h1b_category
```

For the historical successor replay, use `successor-registry.json` from the sealed evidence directory with the checker at `855797b`. The two sealed stages of `39e3064d` produced identical receipts for 28 distinct capabilities, 31 binding rows and 430 facet memberships. Three capability IDs each had two bindings and counted once. The class counted separately. The 22 compatibility and nine exact lookups matched, and none of the 77 rows outside both views appeared. The legacy SQLite and lookup views and the saved compatibility coverage matched the parent. The earlier compatibility-only stage also passed. In a private successor copy, swapping `sort_lines` and `trim_lines` between their families preserved the complete ID set and every family size. The checker reported both wrong memberships, with every other comparison passing.

All 1,599 candidate pins verify. The successor-bound supported legacy ledger matched the prior audit. The protected replay delivered five B63 programs and refused two per arm, with 25 passing checks per arm. Private snapshot activation and rollback passed H010 and the captured checksum. The parent SQLite projection under the successor manifest pin was refused before build. [Category and protection receipts](evidence/v5-harness/t8-h1b-category-readback.json)

The first remaining H1b gap is category projection into the other views required by §4.12. SQLite classifies `x01/named_lists` as `files_storage`. Its exact lexical source document contains only its behavior description and the deductive rule files declare no category membership relation. The 22 lexical and 23 deductive members are unchanged from `6f61746d`. Brick-miner should project declared category paths and membership facts from the same bindings into staged Tantivy and Soufflé. Main can verify their exact sets and exclusions on the resulting generation. Keep the candidate isolated.

### H1b live category discovery and reproducibility

Coverage registry revision 3 pins `88848f72`. The checker derives direct paths, parent closure and aliases from the qualified contracts. It queries SQLite, reruns Soufflé and joins both the live Tantivy passage and document IDs to the pinned lexical source shard. The reference reader needs an index lock, so it opens a private copy of the pinned index files. The old `39e3064d` registry fails at the missing discovery interface while the other category comparisons pass. On `88848f72` all 44 paths, 59 alias pairs and 115 exact row memberships agree. The 31 inherited memberships include `x01/named_lists` under `technical/files_storage`. Seventy-seven excluded rows stayed outside lookup. Independent readback rejected a count-preserving membership swap in each view, including a live index swap with an unchanged source shard.

The clean miner checkout built the full discovery stage from `6f61746d` and replayed the increment from `39e3064d`. Both reproduced the live category observations. Across both rebuilds, the supplied stage and the producer repeat, every non-index member, the category segment payloads and normalized `meta.json` matched. The strict comparison that replaces only generated segment IDs failed on the order of seven names in `.managed.json`. The original raw verdict remains in the evidence. Tantivy 0.26.2 deserializes and serializes those paths as a `HashSet<PathBuf>` in the pinned reader and indexer sources. Registry revision 4 compares this file as unique names, maps verified segment IDs, verifies every pinned member in each of the three stages and requires matching live Tantivy, SQLite and Soufflé results. It reports raw managed-file hashes and the strict verdict. A permutation passed, and repinned controls with a missing name, duplicate name, unpinned name or changed segment payload failed. [Equivalent-content receipts and controls](evidence/v5-harness/t8-h1b-category-equivalence.json)

Run the pinned comparison with the shared harness from the repository root. Use a new receipt directory on the corpus.

```sh
registry=experiments/boilerplate/stress/v5/harness_h1b_category_registry.json
registry_sha=$(sha256sum "$registry" | cut -d' ' -f1)
build/native/unllm-harness run "$registry" "$registry_sha" NEW_CORPUS_RECEIPT_DIR \
  --fixtures /run/media/whisper/UNLLM_CORPUS --test main.h1b_category
```

The checker derives the expected `u84` membership from the qualified class contract and the pinned vocabulary. The direct paths are `technical/application_state/queue`, `application/scheduling` and `application/desktop_applications`. The inherited path is `technical/application_state`. The successor check can use the derived alias pairs and class contract digest from the receipt.

All 1,616 supplied pins verify, and supported inventory observations match the prior ledger. The exact candidate passed five delivered and two refused B63 cases per arm, 25 fixture checks per arm, H010 and private rollback with the in-flight checksum. The mixed projection was refused before build. The qualified `u84` class still resolves through class lookup and declares technical and application facets, while this discovery view covers row bindings. Keep the candidate isolated. [Live results, mutation controls and reproducibility difference](evidence/v5-harness/t8-h1b-category-discovery.json)

### H1b class successor and exit audit

Registry revision 5 uses the same replay command on `1822836c`. The independent checker reads typed class identities, recomputes the category closure and checks exact memberships and aliases in SQLite, fresh Soufflé output and live Tantivy queries. The class implementation header digest and contract digest both match `u84`. Four class memberships and five alias matches reproduce the frozen expectations. All 115 exact row memberships match the prior generation, and all 77 excluded active bindings stay outside lookup. Both independent rebuilds compare equal with only generated segment IDs mapped. A repinned SQLite type change failed, and the prior discovery schema still passed its separate replay.

The nine supported legacy locations reproduce their previous asset and provenance joins. The same ledger marks all nine admitted opt-in bindings pending in its reviewed-stage input and omits their contract links. The audit joins all 31 exact staged row identities to ledger revisions and verifies the raw binding digests. All 22 compatibility contract links match. The missing opt-in links include `x01/named_lists`. The exporter builds its admitted set from compatibility contracts and class contracts. Brick-miner can use the validated exact binding view to join opt-in contracts and keep their distinct admission scope. Main can replay the same exact join.

All 32 admitted contracts retain their versioned fingerprint and claim assessments. The ordinary prepublication mining path has shared qualification evidence for one reviewed API. The exact class successor passed 25 B63 checks per arm and H010 plus the captured checksum during private activation and rollback. The checksum still has the previously observed partial-write limitation under forced failure. Keep the candidate isolated and H1b open under §4.5 until the ledger is corrected and reviewed. [Exact join, receipt pins and exit recommendation](evidence/v5-harness/t8-h1b-class-exit-review.json)

### H1b exact reviewed-stage ledger join

Revision 5 of `harness_h1b_legacy_coverage_registry.json` enables `exact_reviewed_stage` in the existing `main.h1b_legacy_coverage` runner. Run the supported coverage replay above with this revision. For a new ledger of the same package, pin its run directory, ledger and summary in the registry. Use a fresh receipt directory. Keep the class/category, protected delivery and private rollback receipts tied to `1822836c`.

The checker reads admissions from the pinned compatibility, opt-in and class contract views. Each admitted entry requires one reviewed-stage occurrence with the exact ordinal, raw binding or class metadata, implementation header, revision, contract digest, qualification and claim statuses. It checks the explicit opt-in provenance against the pinned record, original manifest and source registry and refuses opt-in links outside the reviewed stage. The frozen export links 22 compatibility rows and one class and leaves nine opt-in rows without contract links. The repaired export `f2eea6e3` and its repeat link all 32. Across 68,210 occurrences, the only nine changes are reviewed-stage opt-in links. Swapping the contract hashes for `archive_files` and `archive_files_zip` preserves all 32 nonempty links and triggers two exact-link failures.

This closes the staged ledger discrepancy. H1b stays open for shared ordinary mining beyond the single reviewed `reverse_record_bytes` API. An eligible approved source through ordinary intake and a missing-qualification refusal should establish the next coverage increment. Production activation remains a separate reviewed decision. [Pinned checker, regression receipts and exit recommendation](evidence/v5-harness/t8-h1b-exact-ledger-join.json)

### H1b two-API mining and bounded exit review

A clean miner checkout at `e3ea3b9` ran `.build/v5-miner pilot`. All 18 jobs completed on their first attempt. The resulting stage `48a25553` reproduced the sealed `1a1b9556` pilot's contracts, SQLite, semantic ports, executable bundle, direct evidence and ordinary receipts byte for byte. Main independently built the checksum consumer and passed five successful file checks and two expected refusals. Live Tantivy found `line_xxh32` for `checksum`. SQLite resolved the seed-zero role and Soufflé inferred the tested strings-to-integers transform. The two contract fingerprints and their compiled-program lineage matched the original recordings.

The shared gate checks exact binding, implementation and source identity, joins direct and ordinary receipts to their programs and checkpoints, checks controls, derives observation fingerprints and seals the stage. The approved XXH32 profile retains its signed runtime and extraction checks, direct client, seed and NUL mutants and checksum oracle. The byte-reversal profile retains its byte-sequence client, identity mutant and extra JSON sequence oracle. A private copy of the fresh queue removed only `line_xxh32.shared_direct` from committed materials, refreshed the materials tree and ledger receipt, and ran ordinary `resume`. Integration failed on that exact missing field and staging recorded zero attempts.

Review `1822836c` with ledger `f2eea6e3` as the separate isolated catalog. Its audited inventory includes 105 active bindings, nine legacy locations and 32 exact admitted contracts. Earlier live category and strict rebuild evidence applies. B63, H010, checksum and atomic private rollback apply to that exact pin. Existing interruption receipts and the new stale-rule, stale-vocabulary and duplicate-provider refusals support integrity review. Both currently approved API profiles passed the ordinary shared gate. Broader API profiles and unverified historical loader formats remain outside this evidence. The candidate is ready for bounded H1b review. Production activation requires separate approval for the reviewed pin. [Independent receipts and clause review](evidence/v5-harness/t8-h1b-two-api-exit-review.json)

### H1b ordinary default pointer rehearsal

The bounded technical review accepted catalog `1822836c` with ledger `f2eea6e3`, using the separate two-API pilot as mining integration evidence. The ordinary runner first failed with `BRICK_COMPONENT_CATALOG` unset. The pointer selected the reviewed package, and the runner looked for `providers/contracts.json` at its top level. H010 reached the disabled editor without a catalog planning configuration.

The ordinary runner now resolves the default pointer to a path once. Legacy bundles use that path directly. For reviewed packages, `brick-provider-plan capture-catalog` checks the manifest and executable bundle join and records both paths and digests in `catalog-snapshot.json`. The ordinary planner and compiler consume the captured bundle path. The checksum lookup consumes the captured package path and manifest digest. Explicit legacy bundle overrides and the disabled selector retain their established behavior.

The private trial uses a writer lock, stage verification, an atomic pointer rename and the pinned predecessor. It pauses the ordinary offline interpretation after default capture, rolls the private pointer back to `e4564e30`, checks the captured checksum lookup and then lets H010 finish. All five checksum and all five H010 cases passed. A fresh default H010 run used the restored predecessor, and an explicit legacy override passed while the package was selected. Mixed projections, a detached package and a stale bundle checksum were refused. The original override-based snapshot receipt reproduced byte for byte.

```sh
cmake --build build --target v5-catalog-publication-trial
evidence="$CORPUS_MOUNT/unllm/experiments/v5-h1b-default-pointer-evidence-OXq7XxOI"
build/native/v5-catalog-publication-trial "$CORPUS_MOUNT" "$evidence/publication.json" \
  "$BGE_DIR" "$NEW_RUN_DIRECTORY" \
  experiments/boilerplate/stress/v5/catalog_snapshot_fixture.json --default-pointer
```

Use a new run directory directly under the mounted corpus's `unllm/experiments` directory. The trial writes its pointer only inside that run. Production activation requires separate approval for the accepted catalog and ledger, with `e4564e30` as the rollback target. [Pinned procedure and receipts](evidence/v5-harness/t8-h1b-default-pointer.json)

### H1b repository-maintenance release check

The ordinary maintenance CLI reproduced a missing `active/SHA256SUMS` when the private pointer selected `1822836c`. Maintenance now captures the pointer once and uses the shared reviewed-package resolver when the catalog has a nested executable bundle. `UNLLM_MAINTENANCE_CATALOG_SHA256` still pins the executable bundle's `SHA256SUMS`: `436db926` for the reviewed package and `e4564e30` for the legacy generation. The component metadata must match that checksum file.

The frozen P7 task and clean `003d16f` checkout repeated through the ordinary CLI with networking isolated. Lookup searched 87 reviewed and 84 legacy component records and returned the same eight ranked hits. Both retained the existing `missing_semantic_patch_constructor` outcome, with zero patches or runtime model calls. Both crossed bundle pins and the outer package pin failed before reading the catalog's component metadata. The restored legacy result matched the original normalized result byte for byte. After the resolver extraction, the ordinary private H010 and checksum publication/rollback trial reproduced its exact prior receipt.

The main checkout has two default production readers of the pointer. The integrated runner passes the captured executable bundle to assembly and the package identity to qualified lookup. The maintenance CLI uses the bundle and the caller's pin. Frozen research replays have separate explicit inputs. The end-user-100 supervisor's implicit baseline check requires the old pointer and accepts `--catalog` and `--digest` for an explicit arm. The mined-row replay's legacy DuckDB fallback can be pinned through `B42_RUNTIME` when its supplied bundle lacks that runtime. Keep the recorded legacy paths for those comparisons.

For a separately approved release, deploy the shared resolver with the maintenance worker before changing the pointer. Maintenance callers use `436db926` after the switch and `e4564e30` after rollback. The private publication rehearsal starts with the exact legacy baseline selected.

The sealed run contains `probe.sh`, the frozen task, both builder and catalog pins, traced reads and all seven normalized replies. To replay, build `unllm_cli`, clone the main history into `NEW_RUN_DIRECTORY/checkout` at `003d16f0378ced1e850ee48650d3ecdd66f122d5`, and copy the frozen task to `NEW_RUN_DIRECTORY/input.json`. Point `NEW_RUN_DIRECTORY/private/boilerplate/active` at either immutable catalog path from `selected-paths.txt`. Run `bash SEALED_RUN/probe.sh "$PWD" NEW_RUN_DIRECTORY NEW_ARM EXECUTABLE_BUNDLE_SHA256` from the main checkout. Compare the normalized arm result with `comparison.json`. [Pinned release check](evidence/v5-harness/t8-h1b-maintenance-pointer.json)

### H1b live catalog activation

The approved switch selected package `1822836c`, with ledger `f2eea6e3` and executable bundle `436db926`. The installed `unllm-upgrade` launcher already routed to the tested checkout. Its worker hash and a pre-switch legacy lookup verified the running entry point. The publisher checked the exact predecessor `e4564e30`, wrote a sibling rollback link and replaced `active` by rename under the writer lock. The maintenance smoke caller supplied the reviewed executable bundle pin explicitly.

With `BRICK_COMPONENT_CATALOG` unset, the live runner captured the reviewed package and passed all five H010 cases. The projected lookup used that capture, chose `line_xxh32` and passed five checksum cases. The ordinary maintenance CLI searched 87 records and reproduced the pinned release result. Final pointer, package, bundle, ledger and predecessor readback passed. The legacy bundle remains available for rollback. Miner and RSI controls keep using their explicit legacy bundle pin. [Activation receipt and exact pins](evidence/v5-harness/t8-h1b-live-activation.json)

### H6 public integer-array demand baseline

The development task counts signed 64-bit JSON readings and writes a singleton JSON array. Its typed obligation and 13 development checks were frozen before running. The same native semantic builder received the exact task on the legacy and promoted catalogs, with a 30-second limit, network isolation and zero supplied operations. Both scored 0/1 and reached zero behavior checks. The legacy arm could not open a reviewed package manifest. The live arm accepted the typed obligation, completed direct-binding lookup and issued a catalog-review gap before emission. The normal `unllm --spec` dispatcher refused the same semantic task version on both arms. Two restricted repeats reproduced the recorded decisions and gap bytes.

Read-only inventory found neither `in:application/json → integers` nor `integers → integers` among 105 legacy raw rows, 108 live raw rows and nine live opt-in rows. Five distinct JSON reader implementations refused a nonempty integer array in both bundles and accepted their existing positive shapes. The same live builder selected `x20/item_count` and `j85/write_numbers` for four text records and produced `[4]`. This localizes the first catalog gap to the reader, with a separate integer measure still open. The ordinary gap review scheduled zero jobs.

To reproduce the original matched attempts, copy `task.json` and `protocol.json` from the sealed run into a fresh corpus run directory. Invoke `bash SEALED_RUN/replay.sh "$PWD" NEW_RUN legacy` and repeat with `live`. The public handoff includes the goal, its original gap receipt and the first edge for scoped source review. The earlier count lead has the same requested behavior, and the independently scored cumulative-byte-length task takes text input. A structurally different transfer was pending at this checkpoint. [Baseline and public handoff pins](evidence/v5-h6/integer-array-demand.json)

### H6 integer-array acceptance replay

Build and run the same command for the legacy bundle, live catalog or a future reviewed successor. Use the catalog's executable checksum pin for legacy layout or package manifest pin for the reviewed layout. The frozen input directory stays fixed.

```sh
cmake --build build --target v5-demand-acceptance
freeze="$CORPUS_ROOT/experiments/v5-h6-integer-array-demand-2p8AXElF"
build/native/v5-demand-acceptance build "$CATALOG" "$CATALOG_SHA256" "$freeze" "$NEW_RUN"
```

The runner verifies the three frozen inputs and gives the dedicated typed builder only the task. It preserves the 30-second construction limit and the 1 MiB output limit. A separate 30-second scoring budget covers all 13 public cases after successful emission. The receipt records the native decision, selected plan steps, emitted executable digest, per-case outputs and verdicts, or the first blocking stage. The command exits 0 for a passing build, 2 for a blocked build, 3 for incorrect behavior and 1 for invalid input or an infrastructure failure. This command exercises `v5-semantic-build`. The application `unllm --spec` dispatcher remains a separate intake path.

Both baseline arms reproduced their original outcomes and executed zero behavior checks. The live gap and decision were byte-identical to the frozen baseline. The two C++ scorer controls used `score-control PROGRAM SHA256 "$freeze" NEW_RUN`. The reference passed 13/13, and the seeded empty-input error failed the sole changed case at 12/13. Both controls carry zero construction credit. The original text-count control compiled in the same restricted sandbox and reproduced its prior plan and executable. Four receipt repeats matched byte for byte, and wrong catalog, oracle and control pins were refused. The independently sealed transfer `ada703b2` remains with the evaluator. [Replay and control receipts](evidence/v5-h6/integer-array-acceptance.json)

### H6 GCC 15 comparison

The screened `std::size` header matches the installed GCC 15.3.0 header byte for byte. The replay mounts `/usr/bin/g++-15` over the builder's `/usr/bin/c++` inside a private namespace. The original builder, scorer, 13 cases and budgets stay pinned. Emitting the existing text-count control executed GCC 15's frontend and opened the exact screened header. The generated executable returned `[4]` and loaded the installed `libstdc++.so.6.0.36` from the GCC 16.2.1 package. The replay pins that shared runtime and rejects a changed digest.

Both baselines remain 0/1. Legacy stops at package layout, and live stops at qualified-provider lookup. Each repeat matches its receipt byte for byte. The only receipt difference from the GCC 16 run is the generated-program compiler pin. The system compiler remains GCC 16.2.1 and production remains on `1822836c`.

```sh
run="$CORPUS_ROOT/experiments/v5-h6-gcc15-comparison-zouvvdO0"
bash "$run/replay-gcc15.sh" "$PWD" "$CATALOG" "$CATALOG_SHA256" "$NEW_RUN"
```

Run from the main checkout with its pinned native binaries and a fresh corpus output directory. Use the same command for a reviewed candidate. [Toolchain, trace and baseline pins](evidence/v5-h6/integer-array-gcc15.json)

### H6 public integer-array candidate

The frozen GCC 15 command selected `read_json_integer_array_input → integer_sequence_count → write_numbers` on candidate `d957f036`. The legacy and live arms had each scored 0/1. The isolated candidate delivered 1/1 and passed all 13 public cases, with the same goal, oracle, builder, scorer and limits. Main matched the miner's receipt, generated C++ and every case directory. An independent repeat reproduced the executable digest and receipt. The ordinary application `unllm --spec` path still refused the semantic task version before construction.

Two private controls exercised necessity at the dedicated typed entry. Removing only the reader's connector left its callable and qualified metadata present. The counter was still selected, and the planner reported one JSON-to-integer-sequence hole. Removing the counter from both raw and typed projections yielded `no_qualified_provider`. Neither control emitted a program. Both controls reproduced their exact manifests and their receipts after omitting the build path in the diagnostic. The retained writer was common to the successful program and both controls.

Replay with the GCC 15 command above, using the exact isolated package and manifest pin in the receipt. That package omits four views inherited from production. Miner owns their restoration. The evaluator holds transfer freeze `ada703b2` for its separate score. Production still selects `1822836c`. [Public comparison and removal controls](evidence/v5-h6/integer-array-candidate.json)

### H6 cumulative numeric review

Candidate `1862d4b8` restores all four inherited interfaces. The exact binding and retained import records match the live generation. SQLite, live Tantivy and fresh Soufflé agree on all 121 row memberships, retaining the 115 from live, and all four class memberships and five class alias matches. The inherited 77 exclusions and the new uncounted reader connector produce zero lookup leaks.

The first failing check is the compatibility family tally. The advertised `compatibility_coverage` reference still points to the 22-entry historical snapshot at `evidence/qualified-category-parent.json`. The candidate's compatibility contracts require 24, including `algorithms/integer_sequence_count` and `files_storage/read_json_integer_array`. The outer coverage report and live indexes include the two operations. Brick-miner can publish a current compatibility report and preserve the historical pin in its provenance.

The original shared rebuild check refused both fresh package copies at `packs/brickcontracts/tantivy/.managed.json`. It normalized the category index alone. A diagnostic comparison applied segment ID mapping and managed filename set comparison to both changed indexes. Their payloads and all other file pins matched, and both copies reproduced the candidate's live lookup and category readback.

The frozen GCC 15 command passed the 13 public cases and matched the producer receipt and executable. Separately, the evaluator reports 0/1 twice on the independent transfer at this exact pin. The private publisher and default H010 entry refused the candidate's `local additive staged review` status before candidate delivery. Restoring the live generation in the private root recovered all five H010 and five checksum cases. The candidate stays isolated. [Cumulative comparison, rebuild and protected receipts](evidence/v5-h6/integer-array-cumulative-review.json)

### H6 shared rebuild check

The shared category checker now compares the compatibility and category Tantivy indexes separately. It maps generated segment IDs within each index and compares the managed filenames as a unique set. It retains the raw managed and metadata hashes and reports whether segment ID mapping alone suffices. All other pinned bytes must match. The checker replays the compatibility titles and exact document joins using the live Tantivy reader and reruns the category readback through Tantivy, SQLite and Soufflé.

Both frozen rebuilds of `1862d4b8` passed this check across all 1,646 pinned files per catalog. Both matched all 25 compatibility documents and 13 title queries, 121 exact row memberships and four class memberships, with zero lookup hits from the 78 exclusions. The strict segment-ID-only verdict remains false. The shared check refused a changed store payload and a missing managed filename in each index. Permuting both managed lists passed equivalence, and the identity arm passed the strict verdict. The older category and class registries also passed. Run the pinned replay in a new empty directory with the rebuilt `v5-h1b-category-check`. The replay reproduces the equivalent rebuilds and asserts the separate failing 22-of-24 compatibility coverage result. [Replay, receipt and controls](evidence/v5-h6/integer-array-rebuild-equivalence.json)

### H6 final local review of the numeric pair

The coverage repair on `e36d8bf5` passed all 24 exact compatibility family memberships. The reader-only control passed 23. Both preserve the archived 22 memberships and their original parent manifest byte for byte. Two full staging runs from a clean build of miner `25804a4` each passed the shared check across all 1,649 pins. Live readback matched 121 row memberships and four class memberships and returned zero hits for 78 excluded bindings. Replaying the checker reproduced both receipts byte for byte.

The frozen GCC 15 typed entry passed 13/13 again with an identical executable and case results. The evaluator scored 0/1 on the independent task for this exact pair. In a private corpus, both the publisher and the default H010 runner refused the local review status and ran zero candidate cases. The active generation passed H010 5/5 before and after private restoration and the checksum 5/5 after restoration. The smoke wrapper now checks the bundle digest in the planner configuration and the package digest in the captured snapshot. Production remains on `1822836c`. The pair stays in local review while the evaluator considers the transfer miss. [Final local receipt and replay](evidence/v5-h6/integer-array-final-local-review.json)

### H6 public English intake

The documented file-to-file runner received the exact frozen ballast-readings request. Both arms used the documented local bundle override, a private corpus root and the same GCC 15 sandbox with networking and models disabled. The process traces show each arm opened its pinned bundle contracts. The prompt and vocabulary matched byte for byte. Both then stopped at `interpret_response_failed`. The ordinary runner calls the hosted interpreter even with the editor disabled. Under the zero-model constraint its subprocess stops at OpenCode command discovery. Neither arm reached provider selection, compilation or any of the 13 behavior checks.

The private default pointer control reproduced the same intake result on `1822836c` after capturing the reviewed package and bundle pins. On `e36d8bf5` it read the package manifest and refused the local review status before opening bundle contracts. A repeat reproduced the paired receipt byte for byte. The typed public 13/13 and independent 0/1 remain separate results. Production remains on `1822836c`. [Paired receipt and replay](evidence/v5-h6/integer-array-public-english.json)

### H6 native English intake

The existing H5a symbolic CLI received all 428 bytes of the same request as one argument after `--`. The pinned ONNX-disabled installation ran with models off, fresh state, and the frozen offline limits. The trace shows one symbolic worker and one ACE process. The CLI exited 0 and its JSON returned `status: error` with `ACE program parser error: too many words`.

The text contains six sentences on one line. The engine trims the final newline and sends the line to ACE as one input. The diagnostic arrived before grounding a goal, asking for clarification or touching the catalog. The trial stopped at that first result. The staged arm and all 13 behavior checks remain unrun for this entry. The next intake question is whether bounded sentence parsing and linking can admit the unchanged request under the same limits. [Single-attempt receipt and replay](evidence/v5-h6/integer-array-native-english.json)

### H5 and H6 warehouse stockout comparison

The exact English request hit the ACE word limit before clarification or catalog access in all three arms. An independently authored file goal used the same CLI and budget. Live `1822836c` and reader-only `cb664994` returned `no_qualified_provider`. Pair `e36d8bf5` considered `integer_sequence_count` and returned `incompatible` on role, unit and cardinality. The proposed run-length role and day unit were unrecognized in all three vocabularies. The two staged catalogs contain the same qualified JSON int64 reader, and no trial reached reader use, planning or compilation. Two six-arm replays matched, with zero executables and zero of the five public examples run. [Pinned inputs, receipts and replay](evidence/v5-h6/stockout-transfer.json)

### H5 and H6 desktop parts impact comparison

Quick’s first unresolved clause was sentence 1 on both profiles. Continuing in Guided preserved the original request through save and reopen. The scripted reviewer identified the JSON name-to-list shape provisionally, then skipped the transform question because its choices were parallel layers and UTF-8 byte length. The separately authored structured goal stopped at native admission, where the reviewed pipeline requires `prerequisites → layers`. All parts arms stopped before lookup or compilation and ran zero of nine public behavior observations. Separate exact queries found the qualified graph reader and scheduler in both catalogs. The live work planner exercised those bindings through two opens and a cycle rollback in one window. The same planner build on the staged pair stopped before lookup at the historical desktop catalog status gate. [Paired scorecard, executable control and replay](evidence/v5-h6/parts-impact-comparison.json)

### H5 and H6 desktop workshop lending comparison

Two matching replays used native `b998883` and Guided `d9ce417` on parent `e36d8bf5` and child `0a744907`. Quick reported an opening-sentence grounding refusal after preserving 19 sentence spans. One earlier child trial hit the same 30-second deadline before returning a reply. Guided kept the exact request, took one chooser answer and skipped the reader question because none of its six choices described LF-delimited tool codes. All 19 clauses stayed open after reopen. The separately authored goal stopped at desktop pipeline admission before lookup. No route compiled or ran any of the 30 behavior observations. A separate resolve-only file-goal check verified the child's exact LF reader claims and reproduced the parent's missing-contract result. [Scorecards, pins and replay](evidence/v5-h6/workshop-lending-comparison.json)

The structured inventory Open slice now builds twice on the isolated LF claim catalog `0a744907`. The ordinary CLI uses the exact detached `x09/read_lines` binding with its reviewed LF framing and separator claims. A typed ASCII alphabet, nonempty rules and exact uniqueness validate the candidate before the visible list or selection changes. Both identical programs pass ten same-window checks and eight native validations. Each Qt driver attempts eight read-only opens, including a missing path. Parent `e36d8bf5`, missing authority and crossed authority refuse before compilation. The 30-step lending workflow, including FIFO handoff and restart, remains unrun. [Open slice, refusals and replay](evidence/v5-h4/workshop-inventory-open.json)

The full structured desk now builds through the ordinary CLI on `0a744907`. Two byte-identical programs pass all 30 public observations across three fresh processes per driver and sixteen native validations each. Request and FIFO Return key state by canonical inventory path and exact tool code. The visible borrower and waiting queue match through exact-name rejection, identical files at separate paths and both restarts. An actual 169-byte save cap causes `EFBIG` on the temporary store file. The visible prior loan and waiting list survive, the previous store remains byte-identical, and another process restores them. The saved receipt records the generic Qt error shown to the user. [Structured lending, scores and replay](evidence/v5-h4/workshop-lending.json)

The frozen workshop request now continues from Quick to Guided in the same window on `af4afcd` and `0a744907`. Each replay uses 21 scripted answers with citations, 19 source confirmations, one explicit approval and one Build. The actual approved goal matches the structured behavior, and both delivered programs pass all 30 public steps and sixteen native validations. The exact reviewed line reader serves nine read-only opens per driver. Skipping Return or choosing FIFO against the last-waiter request leaves that clause open after reopen, with approval and export blocked and zero builds. The existing Qt builder and persistence suites pass. [Guided scorecard, controls and replay](evidence/v5-h5b/guided-workshop-lending.json)

The old Guided widget approved exact matching for a request to ignore ASCII letter case. Its delivered program queued `bo` while `Bo` held DRILL, failing the contrast at step 26. The shared review now checks the whole cited comparison. A fresh draft and a previously mapped draft regenerated from public text both reopen with S11 unresolved, approval blocked and zero builds. The exact-name request emits the previous executable and passes 30 public steps and sixteen native validations. The Return Skip and last-waiter controls match their prior zero-build scorecards. [Name-rule regression and public replay](evidence/v5-h5b/lending-name-review.json)

### H5 and H6 desktop calibration comparator

Two paired trials used native `3661536` and Guided `21de2b4` on live `1822836c` and reader-only `cb664994`. Quick preserved 12 sentence spans and first stopped at grounding the opening Build clause. Same-window Guided accepted the chooser answer and kept all source clauses open after the reviewer skipped the reader menu. Its integer option covers positive millisecond durations. The separately authored goal specified two ordered signed-int64 streams and the exact comparison, threshold, replacement and reset rules. Desktop admission declined the comparison effect before either manifest was opened. A separate batch check verified the staged reader. The application trials recorded zero reader calls and all 19 window checks remained unrun in every arm. [Pinned inputs, scorecards and replay](evidence/v5-h6/calibration-comparison.json)

The unchanged calibration spec now builds through the ordinary desktop CLI on `cb664994`. Two builds emit identical binaries and each passes all 19 window steps and 26 native validations. The pinned reader serves both Open actions and makes 11 read-only file calls per window. Apply and Clear make zero. Native code uses the declared operands and exact widened subtraction. Failed replacements preserve the prior data and report. Reversing only the declared operands flips the signs, including both wide errors, with the same filtered samples. Live has no qualified reader and the missing-opt-in control refuses the staged catalog before compilation. [Structured delivery, controls and replay](evidence/v5-h4/structured-calibration.json)

Both public calibration requests now continue from Quick to Guided in one window on `cb664994`. Each faithful arm takes 13 scripted answers and 12 source confirmations, preserves its cited subtraction order through reopen, and builds after explicit approval. Both directions pass all 19 public window checks and 26 native validations in each of two matching replays. The reader question discloses the 10,000-row limit per file and the app makes 11 read-only opens per window. Skip and both crossed orders leave the subtraction clause open after reopen and start zero builds. The isolated trial uses a separate question registry within the existing bound. [Reviewed orders, scores and replay](evidence/v5-h5b/guided-calibration.json)

One pinned window, registry and delivery profile now serve calibration and rehearsal cues in both orders. Each request opens a fresh Quick draft. After Continue, the cited operation answer selects either 12 calibration questions or 11 cue questions from one 24-question registry. After save, reopen and explicit Build, calibration passes 19 public steps and cues pass 16 public and ten wide steps in both orders. The programs use the same verified staged reader, with 11 and eight read-only calls per window respectively. Skipping the operation exposes zero dependent questions and starts zero builds. [Shared session evidence and replay](evidence/v5-h5b/guided-shared-integer-desktop.json)

Revise answer now removes the prior operation's dependent answers and reopens their source clauses. Both previously reviewed drafts reproduce the stale-reader bug on `21efa71` and expose the replacement reader after repair. Two recovery replays preserve the request and confirmed read-only source-access decision. They reach a saved draft with only the replacement reader and its source clause open. Skip leaves approval, export and Build disabled and starts zero jobs. The reviewer resumes that question and explicitly approves the corrected goal. Calibration passes 19 public steps and cues pass 16 public and ten wide steps in both replays. [Operation revision, preservation and replay](evidence/v5-h5b/guided-operation-revision.json)

### H5 and H6 desktop rehearsal cue comparison

The same shared desktop installation ran the frozen rehearsal request on live and the reader-only stage. Quick reached the parser word bound. The fallback kept the ten clauses, but a fresh Guided window was needed to select the desktop profile. The scripted reviewer answered the chooser question and skipped the reader question because none of its choices described an integer array. The separately authored goal stopped before lookup because the desktop pipeline admits prerequisites to layers. Zero of the 16 cue checks ran. A separate lookup found the staged reader in the compatibility projection and zero hits for the qualified desktop effect. A supported parts control reached lookup and validated on live. It stopped at the staged manifest status on the reader-only catalog. [Matched scorecards, pins and replay](evidence/v5-h6/rehearsal-cue-comparison.json)

The isolated structured Open slice now consumes the reader-only batch through the pinned verifier and matches its member by effect and ports. Two builds produce identical executables and pass eight native checks and eight same-window input checks each. Exact decimal display preserves both occurrences of 9007199254740993 and the maximum int64. Malformed, empty and nonpositive inputs retain the prior rows, and a valid recovery replaces them. Live has no eligible reader. Crossed proof, missing opt-in and an unrelated staged graph goal refuse before compilation. Intervals, Find and the 16 full-app checks stay open. [Verified selection, scores and replay](evidence/v5-h4/desktop-ordered-integer-open.json)

The unchanged structured cue goal now builds on the isolated reader-only catalog. The verified signed-int64 reader feeds checked 128-bit interval endpoints. Find uses the typed endpoints for half-open selection, and the view displays exact decimal values. Two builds produce identical executables and each passes 16 public steps, 10 wide steps and 14 native checks. The wide total is 9241386435364257794 ms. Live still misses the reader and the crossed proof and ordinary staged guards refuse before compilation. [Structured cue delivery, scorecard and replay](evidence/v5-h4/structured-rehearsal-cues.json)

The frozen English cue request now reaches Guided desktop Build in the same window after Quick hits its parser bound. Each of two scripted runs records twelve answers and ten source confirmations, save/reopen, and explicit approval. The reader question states the 10,000-row and signed-int64 implementation limits. The existing verified stage reader builds the same approved goal twice with byte-identical executables. Each passes 16 public and ten wide steps and 14 native checks. Skipping the shared-boundary rule or choosing the ending cue keeps approval blocked after reopen and starts zero desktop jobs. [Guided transcript, scorecard and replay](evidence/v5-h5b/guided-rehearsal-cues.json)

The public offline comparison regenerates the parent ending-cue draft from the exact request through Guided review and Build. Its emitted app passes five of seven checks and fails at 300 and 500 ms. The repaired widget passes all seven starting-cue checks. The ending request and the regenerated mapped draft remain visibly unresolved through reopen. Both start zero builds, as do Skip and the crossed answer. The original delivery passes 16 public, ten wide and 14 native checks. The sealed replay mounts only the public inputs, pinned runtime and the current output directory. Two matrices matched on scores and scripted reviewer effort. [Boundary contrasts, reviewer effort and replay](evidence/v5-h5b/guided-cue-boundary-review.json)

Guided graph choices now carry the unchanged request from Quick to the ordinary `923a961` desktop builder. Each of two attempts retains 13 scripted answers and all ten confirmed source clauses after reopen. The explicit Build produces a checked `reachable_nodes` gap for the selected name, edge columns `1 → 0` and the existing qualified JSON reader. Skip and the reversed answer each keep only S5 open after reopen and start zero jobs. The planner reproduces the frozen window score. The parts app remains blocked at qualification and runs zero of its nine behavior checks. [Cited draft, checked gap and replay](evidence/v5-h5b/guided-parts-gap.json)

The frozen one-edge variant exposed an approval defect. The earlier Guided build mapped S5 and emitted a transitive gap. The transitive oracle includes `cart` on a two-edge path through `frame` to `pin`. The repaired review keeps depth separate from direction. Two fresh one-edge runs, a transitive answer to the one-edge quote and the previously mapped draft all block after reopen, with zero native jobs or new gaps. The old valid transitive draft reproduces its exact goal and receipt. Skip and reversed direction still refuse. The direct-only app remains unbuilt because the desktop builder has no admitted one-edge operation. [Depth witness, saved drafts and replay](evidence/v5-h5b/guided-graph-depth.json)

The isolated one-edge builder now lowers the approved Guided depth to a built-in edge-row query. Two save/reopen/Build runs from the frozen English request produce the same executable and each passes all nine same-window observations. The qualified JSON reader is `x02/named_sets`. Generated code matches the selected name, projects the opposite column, excludes the seed, deduplicates and sorts. Selecting `pin` gives `frame`, `pod` and `rail`. A failed open retains `east` and its prior result. The archived transitive gap reproduces byte for byte and the crossed-depth control starts zero jobs. [Executable, scores and replay](evidence/v5-h5b/guided-one-edge-delivery.json)

One isolated desktop installation now builds the saved one-edge parts explorer and clockwise PNG tool from the same Guided window in either order. The scripted observer reopened both drafts and approved each explicitly, with zero request or answer re-entry. Each parts build passes nine window checks using x02/named_sets and the generated one-edge query. Each PNG build passes 22 native checks plus the two-turn pixel and Save As checks using native Qt operations. The same executable bytes were produced for each app in both orders. The transitive gap remained byte-identical, and four refusal controls started no job. [Shared installation pins, scorecard and replay](evidence/v5-h5b/guided-shared-desktop.json)

### H5 and H6 run measurement

The typed run follow-up carries a signed comparison and threshold, maximal input-ordered runs, trailing inclusion, empty output and the day unit through the ordinary saved goal. The ≤0 and <0 goals differ in one field and yield distinct checked gaps on both staged catalogs. The checker reopens the approved JSON int64 reader evidence. The run arms execute zero readers, planners, compilers or output cases. The pair reproduces the existing count executable and 13/13 checks, while reader-only reproduces the checked missing-counter receipt. Both repeats match and the crossed or changed operation receipts refuse. [Typed operation, reader proof and replay](evidence/v5-h6/run-measure-contract.json)

The H4c stockout follow-up searches signed comparators for the frozen goals with zero supplied examples. The search visits four comparator candidates for ≤0 and one for <0 per call. Accumulation, boundary emission and EOF flushing use a fixed maximal-run template. The ordinary builder compiles the resulting operation between the approved reader and writer. Each of the four catalog and predicate arms passes five public and 21 supplemental executable checks. Separate interpretation checks cover 377 sequences per arm. The original count executable passes 13/13. Both runs match and the two local steps add zero mined bindings. [Stockout scores and retained executables](evidence/v5-h4c/stockout-synthesis.json)

The closed-lap follow-up searches scalar update and emission pairs for matching inputs, boundaries and EOF as well as the comparator. Zero initialization, a one-counter adapter, typed laws and the IR emitter are fixed. The exact lap goal visits 26 candidates per search with zero supplied examples. The ordinary file-goal executable passes six public and 21 supplemental cases, and the interpreted step passes 377 independent sequences. The historical builder refuses the exact goal at schema admission. Its fixed-policy control compiles and passes three of six lap cases. Both stockout executables reproduce byte for byte and count stays at 13/13. Two isolated runs match and add zero catalog bindings. [Closed-lap trial, pins and replay](evidence/v5-h4c/closed-lap-synthesis.json)

The same closed-lap request now reaches the isolated builder from the ordinary Qt window. Quick reports the ACE word limit. The Guided handoff preserves the exact request with zero re-entry. A scripted reviewer answers 18 questions and confirms ten source clauses, then saves, reopens, explicitly approves and builds. The approved goal matches the earlier operation and ports, and the retained executable matches byte for byte and passes 6/6 public cases. Skipping the EOF policy leaves its source and question unresolved across reopen, with zero approvals, builds or behavior cases. The two development replays match after separating their project revision IDs. [Widget actions, delivery score and replay](evidence/v5-h5b/guided-closed-laps.json)

The follow-up reproduced a review defect on the original and companion EOF requests. Crossed choices reached compilation on the previous Qt build, and verification rejected both at 4/6. The isolated shared review now checks the cited EOF and no-marker clauses separately. In two replays, both consistent choices pass 6/6. Both crossed choices and Skip leave approval and export disabled with zero builds after reopening. The explicit two-clause amendment records the original quotes and replacement choice, survives reopen, and builds the verified include program after fresh approval. Previously mapped crossed drafts and a changed amendment quote also fail shared readback. The guard covers recognized explicit clause forms. [EOF comparison, executable pins and replay](evidence/v5-h5b/run-eof-review.json)

The scoped EOF trial uses a new packing-line request that emits the nonempty tail only if a delimiter already appeared. Guided has separate cited answers for the delimiter-present and delimiter-absent cases. Both global choices leave the two clauses open after reopening, with zero approved file builds. The faithful draft retains both reviewed values and shows that the builder needs delimiter history. Its exact typed goal refused in one resolve-only CLI probe with zero compilation. The retained uniform programs score 5/6 and 4/6 against the mixed oracle. Both uniform requests and the amendment control still build and pass 6/6 in each of two matching trials. [Scoped draft, builder refusal and replay](evidence/v5-h5b/scoped-run-eof.json)

The native builder follow-up consumes the identical scoped packing-line goal. The supplied state holds a count and a delimiter-history bit. Bounded search visits 38 comparator, count, emission and history candidates per search, with zero examples. Two ordinary CLI replays produce the same executable, which passes 6/6 public and 22/22 supplemental cases. Both uniform controls retain their previous IR and program bytes and pass 6/6 each. Missing either scoped value or also supplying a global policy refuses before build. Guided approval remains held pending verification that each scoped answer matches its source. [Search budget, typed state, executable and replay](evidence/v5-h4c/delimiter-history.json)

The Guided packing-line follow-up checks the action as well as the delimiter condition before approval. Two replays from the public original and opposite-policy requests preserve the cited drafts across reopen, then explicitly approve and build. Both pass 6/6. Flipping either action or both blocks ordinary confirmation and approval, including for drafts previously mapped by the old widget. Each refusal has zero file build jobs. The explicit scoped and uniform amendments pass 6/6 against the amended policies. Scoped delivery uses the exact reviewed native builder, and the preceding builder still refuses in the widget and at native resolution. [Guided scorecard, refusal receipts and executable pins](evidence/v5-h5b/guided-packing-line-delivery.json)

The whole-condition follow-up adds two public restrictions to a scoped EOF rule. The old widget approves both, compiles executables that miss the added restrictions, and the scorer withholds delivery at 5/6 and 4/6. The repaired shared review requires the complete cited clause and leaves either unsupported count condition visible and unresolved. Both requests and attempted amendments block confirmation, approval, export, and Build after reopening. Previously mapped and amended decisions also fail shared readback. In two runs the original, opposite-policy and both supported amendments retain their executable digests and pass 6/6 each. [Whole-condition receipts and replay](evidence/v5-h5b/whole-eof-condition.json)

### H4 structured desktop log viewer

The complete public log viewer requirements were supplied as a schema-2 desktop specification with explicit TSV, filter, identity, reload and persistence obligations. The ordinary native CLI returns `Unknown field: format` at the TSV Open action before selecting any binding. An admitted JSON record slice compiles. Its first validation stops when Qt selects row 0 in a save check that expected −1. Changing the single initial-selection field to 0 passes 24 checks across 12 regular and sanitized scenarios.

The built-in behavior planner chooses the record list, load, selected-record update and atomic save operators. Direct driver checks preserve supplied order, acknowledge the selected record, verify the saved snapshot and restore that snapshot in a fresh process. Raw TSV is refused, duplicate JSON IDs remain and replacement can discard an unsaved acknowledgement. Groundwork independently found zero exact reviewed live hits for the detached TSV, grouping, row selector and severity-filter bindings. The scoped JSON executable and launch instructions are retained. [Construction boundary, capability inventory and replay](evidence/v5-h4/log-triage-construction.json)

The durable JSON slice keeps acknowledgements by canonical source path and exact event ID. Two ordinary builds and matching regular and sanitized replays kept the mark across append, reorder and fresh-process reopen. An identical second file remained unmarked. A malformed reload kept the previous rows and selection visible, and a failed atomic write kept the saved marks intact. The full TSV spec still stops at format admission, and filtering is open. [Durable acknowledgement evidence and replay](evidence/v5-h4/durable-log-acknowledgement.json)

The keyed JSON viewer now offers All and Errors. It keeps the first row per exact ID in file order and applies exact severity equality to that representative. In two matching replays, acknowledging visible row 0 in Errors marked `evt-03`. Append and reorder kept the mode and mark, moved that selection to visible row 2, and showed eight distinct IDs in All. A fresh process restored the mark, and the earlier application's saved mark file reopened byte for byte. TSV and reviewed provider admission remain open. [Keyed view evidence and replay](evidence/v5-h4/keyed-log-view.json)

The ordinary Qt builder now lowers a typed TSV column projection into that keyed view. The app opens the original raw TSV, maps ID, severity and message, and constructs display and acknowledgement fields internally. Two replays keep the mode and mark through append and reorder with conflicting repeats. Wrong-width rows and malformed UTF-8 preserve the last good view, and a fresh process restores the same-file mark. The JSON control passes. This uses built-in operations with zero reviewed bricks selected. [Direct TSV evidence and replay](evidence/v5-h4/direct-tsv-log-view.json)

The shared Qt reader now rejects an unfinished UTF-8 character at EOF before a TSV or JSON parser can publish rows. The earlier executables silently accepted all six incomplete reloads. Two rebuilt pairs refused all six and retained the previous rows, selection and marks. The corrected files reloaded successfully, including valid TSV rows without a final LF. Existing GUI replays also passed. This is authored typed desktop evidence. [Whole-file UTF-8 evidence and replay](evidence/v5-h4/whole-file-utf8.json)

The frozen English support log request now produces the TSV viewer through Guided review and Build. Two fresh runs recorded 13 scripted answers, six source confirmations and the same executable digest. The generated viewer passed the keyed filtering, reload, restart and incomplete UTF-8 replays. Skipping the severity policy blocked approval and started no desktop build. The native builder selected zero reviewed catalog bindings. [Guided TSV log evidence and replay](evidence/v5-h4/guided-tsv-log.json)

An authored structured desktop goal builds a PNG viewer through the ordinary native CLI. Two runs opened the frozen image, updated the preview after each of two clockwise turns and saved a new PNG with the expected decoded pixels. Both runs preserved the original bytes and refused an existing destination. The planner used native Qt operations with zero reviewed catalog bindings. [Structured PNG evidence and replay](evidence/v5-h4/structured-png-turn.json)

The frozen English PNG request also delivers through Guided review and ordinary Build. Eight scripted answers and four source confirmations produced the clockwise app and its one-word counterclockwise control. Both pairs of builds matched their distinct first-turn pixel oracles and the same half-turn image after two turns. Save As preserved the original. The unanswered direction question survived reopening and blocked approval and Build in both repetitions. No reviewed bindings were selected. [Guided PNG evidence and replay](evidence/v5-h4/guided-png-turn.json)

The independent PNG fidelity control showed that both crossed directions previously built. Guided now blocks both conflicts and preserves a separately recorded amendment, with the original quote and replacement visible after reopen. Matching, answered unspecified, and explicitly amended directions each passed their relevant first-turn and Save As checks. The skipped direction started zero jobs. [Direction amendment evidence and replay](evidence/v5-h4/guided-png-amendment.json)

Guided now blocks a 180-degree answer to the stated 90-degree turn and an 8-byte answer to the stated 12-byte ZIP limit. The first ZIP amendment leaves the second cited occurrence blocked. All three explicit amendments retain their quotes, values and units after reopen. The matching and amended builds pass the public pixel and ZIP flag checks, and neither unanswered quantity starts a build. [Quantity amendment evidence and replay](evidence/v5-h4/guided-quantity-amendment.json)

### H4 structured fleet ledger

The full schema-2 ledger stops at `Unknown field: format` on the XLSX Load action before any planning. An authored fixed-row slice gives the ordinary builder numeric inputs, month-specific replace actions and a separate manual adjustment slot. The first 60-second wrapper expires during sanitized GUI validation. The same inputs and binary pass 58 native checks on a 120-second wrapper retry. Regular and sanitized driver runs compare all 41 defined public balance cells over five stages. The +525 cent delta survives unchanged and corrected-value replacement.

The slice receives cents externally projected from Groundwork's sealed workbook fixtures. A separate load probe refuses all three original workbooks with `File is not valid UTF-8`. The native planner uses built-in UI, assignment and load operators. XLSX parsing, dynamic row reconciliation and durable adjustment identity remain open. [Fixture pins, exact outputs and replay](evidence/v5-h4/fleet-ledger-construction.json)

### H4 dynamic keyed reconciliation

The isolated native builder takes an authored schema-2 JSON reconciliation specification. The emitted Qt app imports dynamic record arrays, replaces the base at the exact composite key and preserves the separately identified adjustment. The old builder rejects the same specification at admission. The candidate passes 32 native GUI checks. A continuous driver replay matches all five public stages, 36 row totals and 41 defined balance cells, including the reordered corrected workbook projection. The +525 cent adjustment stays with June Alder fuel. The corrected fleet total is 349935 cents.

The same emitted application source handles unseen row keys with no spec edit or recompilation. Duplicate and fractional rows, overflowing totals, unknown adjustment targets and conflicting adjustment IDs leave the prior ledger intact. Identical adjustment replay is idempotent. This uses built-in native operators with memory-resident state and no workbook parser in the application. [Exact executable, fixture pins and replay](evidence/v5-h4/keyed-reconciliation.json)

### H4 recoverable keyed ledger

The isolated ordinary builder saves and reopens the authoritative JSON rows and adjustment records using the existing atomic-write primitive. Derived balances are computed again on open. The original near-limit fractional token rounds to an integer on the prior app and is refused before numeric conversion on the candidate. The exact upper-bound integer persists and reopens. A durable adjustment binding accepts exact integer text to avoid spin-box rounding.

Separate processes exercise initial save, fresh reopen, identical and corrected reimports, and recovery after an actual capped write failure. The corrected snapshot keeps the +525 cent adjustment on the moved row. All 36 public row totals and 41 balance cells match. An invalid import followed by save reproduces the prior bytes. The capped write reaches `EFBIG` and leaves the last good snapshot byte-identical. Regular and sanitized observations match. [Pinned executable, snapshots and replay](evidence/v5-h4/durable-reconciliation.json)

### H4 fake-device cancellation

The frozen English device request reached the 128-reading bound without a complete program contract. An authored schema-2 goal with a deterministic fake device goes through the ordinary native Qt builder with the model off. It selects built-in assignment, record append and widget operators and passes 38 native checks. The generated application captures its current setting on Begin, records readings with the setting active at capture, and restores the captured value on Cancel.

Regular and sanitized Qt drivers run the same frozen events. Seven checkpoints and two guard controls agree byte for byte. One window restores 17 after a change to 80, then −42 after changes to 6 and −9. Four readings remain in order. The standalone executable starts offscreen. This development trial uses an in-process setting and log. [Frozen inputs, exact executable and replay](evidence/v5-h4/device-cancel-construction.json)

### H4 file integrity checker

The English request reached the 128-reading bound. The authored schema-2 goal names a trusted SHA-256 manifest and a live directory, and asks for missing and changed paths. Both ordinary native builds return `Unsupported primitive: sha256_manifest_differences` during assignment admission, before provider selection or compilation. The worker receives no fixture data. Zero application cases run.

The separate public fixture check verifies that `sample.bin` still has four bytes after a byte change, `list.txt` is missing and `notes.txt` is unchanged. The observed blocker is admission of a manifest-driven operation that can resolve paths and hash raw bytes. Catalog selection remains untested for this goal. [Frozen inputs, trace evidence and replay](evidence/v5-h4/integrity-construction.json)

The isolated presence slice reuses the typed record loader to import the original manifest's `files` array. The built-in C++ action checks relative regular-file paths against the selected directory. In one window, the app reports only `list.txt` in the read-only live directory, then reports zero missing paths on the restored copy. Regular and sanitized drivers agree on four checks, including unavailable-directory and invalid-path refusals. The traces show the manifest open and the two filesystem status results. SHA-256 comparison stays open. [Executable, patch and replay](evidence/v5-h4/integrity-file-presence.json)

The independent empty-manifest replay reproduced a stale missing path after a valid load. The isolated correction tracks successful loading separately from row count. Check now shows zero missing after the empty manifest loads. Failed and cancelled loads preserve the last report, and Check at startup refuses until a manifest loads. Both Qt drivers agree on nine replay checks. Every visible report labels file contents unverified. The existing §3.2 writer and verifier bind F3 to the original request and catalog `1822836c`. The whole-file byte and digest roles stop at semantic intake. Crossed catalog and obligation pins refuse. [Corrected executable, checked F3 gap and replay](evidence/v5-h4/integrity-current-report.json)

An isolated manifest and vocabulary trial adds `whole_file_raw_bytes` and `whole_file_sha256` to the same catalog contents. The ordinary resolver recognizes the unchanged F3 goal and returns a checked `no_qualified_provider` gap. Both qualified views and the raw bundle have zero bindings on the required structural edge. The original intake result and two trial receipts reproduce byte for byte. An unknown role still stops at intake, stale vocabulary bytes refuse, and per-record XXH32 fails both role and cardinality checks when explicitly compared with F3. [Catalog and vocabulary pins, controls and replay](evidence/v5-h4/integrity-digest-vocabulary.json)

### H4 desktop construction with a reviewed binding

The isolated schema-2 builder admits a C++ Qt action with a typed string-to-integer-sequence contract. The ordinary semantic resolver selects `line_xxh32` on `1822836c`. Emission uses the verified catalog header and the component's `libxxhash` link module. The source and binary digests reproduce. Both ASCII lists match the pinned XXH32 oracle after successive Calculate actions in one window, with both visible results recorded by the regular and sanitized drivers.

The prior worker refuses the input state field at admission. The isolated binding-removal control leaves the byte-length and count candidates available and stops at their incompatible contracts before code emission. The trial used an authored structured goal and left production and the separate whole-file SHA-256 requirement unchanged. Four targeted CTests passed. [Executable, exact binding evidence and replay](evidence/v5-h4/desktop-catalog-transform.json)

The record inspector exercises two actions on the same text input. The earlier worker selected both contracts and then refused x19's retained source identity. The isolated successor joins that identity to the pinned archive witness and copies the verified headers in their bundle layout. The shared compiler scan verifies the dependency on `provider_types.hpp`. Both visible results match each of the two UTF-8 lists in one window, and each action updates its own display. Repinned copies with changed root or dependency bytes both refuse before emission. The assembly configuration receipt and header inventories reproduce, and four targeted CTests pass. [Record inspector executable, receipts and replay](evidence/v5-h4/record-inspector.json)

The ordinary desktop build now exports a checked §3.2 gap when a complete direct lookup has no eligible binding. It binds the saved decision to the admitted specification, action, catalog and Qt build environment. On the historical view, the unknown checksum role routes to intake. The synthetic view recognizes the role and routes both incompatible candidates to catalog review. Both gap and verifier outputs reproduce after two replays. Six crossed-evidence controls refuse, both source-pin failures stop without a gap, and the live catalog reproduces the inspector executable and public widget results. Four registered file-to-file refusal controls pass through the shared verifier. [Desktop gaps, controls and replay](evidence/v5-h4/desktop-action-gap.json)

The desktop builder now completes all independent action lookups before preparing selected implementations. Both frozen action orders make three resolver calls and produce two independently checked gaps. The checksum routes to catalog review, the unsupported code-point request routes to intake, and byte length selects its binding. Both failed builds stop before materialization and compilation. Crossing the specification order, action or report entry is refused. The prior checker reproduces both singleton gap receipts, both source-pin failures stay outside gap export, and the live inspector reproduces its executable and two widget results. [Per-action gap receipts and replay](evidence/v5-h4/desktop-batch-gaps.json)

With discovery configured, failed desktop builds recheck their saved lookups and publish a pinned batch for discovery. Two repeats exported two entries in each action order and one in each singleton control. The selected action, validated inspector and source-pin failures produced no discovery entries. Seven altered-evidence controls refused. The batch points to the original job files. Miner revision `ec0379b` independently read back a fresh reverse-order batch with the registered per-action checker. [Automatic discovery export and handoff](evidence/v5-h4/desktop-auto-gap-batch.json)

The frozen integrity desktop job lowers its typed manifest comparison into a lookup prerequisite for a whole file's raw bytes and a SHA-256 hex digest. The initial trial supplied a pinned link between the original check assignment and F3. Two repeats exported one original-job gap per catalog. The live vocabulary returned it to intake and the expanded vocabulary returned a complete catalog miss. No per-record hash qualified. Miner revision `45c8127` added pickup with the version 1 checker. [F3 desktop export evidence and batch pins](evidence/v5-h4/integrity-desktop-gap-export.json)

Desktop admission now derives the link from an explicit digest command in the structured requirements and records its typed roles and exact source span. The original and reordered paraphrase picked F3 and P19 in two repeats on both catalogs. Eight conflicting, ambiguous or unsupported admission controls stopped before lookup. Four crossed or altered proofs refused readback. The checker reproduced valid archived F3 receipts and supports the new version 2 evidence for Miner pickup. [Source attribution and batch pins](evidence/v5-h4/integrity-desktop-source-attribution.json)

The digest attribution checker now accounts for the full cited requirement before lookup and during proof readback. Six controls previously exported a demand despite a prohibition or unresolved continuation. Two repeats on both catalogs stopped all 24 conflicting jobs before lookup, and the checker refused the six earlier proofs. F3, P19 and an additional reporting paraphrase retained both routes. Six valid archived receipts reproduced byte for byte. [Full-source replay and pickup pins](evidence/v5-h4/integrity-desktop-full-source.json)

### H4 ZIP path budget construction

On `1822836c`, exact lookup selected `archive_files_zip` and reproduced the earlier `byte_lengths` decision. The pinned archive qualification client under Qt's UTF-8 locale returned all six public names in order. The stored-spelling control returned `a/b` for archives storing distinct slash and backslash forms. Ordinary desktop admission refused the record-collection destination, and a reduced text-state draft refused the file-to-sequence edge. Both repeats stopped before provider lookup or compilation. UI display and replacement have zero scored cases. [ZIP fixtures, contract boundary and replay](evidence/v5-h4/zip-path-budget.json)

The revised reported-path request built through a reusable file measurement action on the same catalog. Exact qualification and source checks selected `archive_files_zip` and the earlier semantic lookup selected `byte_lengths`. The generated action passes the ordered vector directly and replaces rows after successful validation. Two builds produced identical executables and visible Qt results for both archives in one window. A filename containing a newline remained one row. Both spelling controls reported `a/b`, and exact-spelling admission stayed closed. The protected text inspector reproduced its executable. [Generated program, checks and replay](evidence/v5-h4/zip-reported-paths.json)

Desktop file measurement now selects an exact qualified reader using its declared effect and ports. Both public goals built twice on `1822836c`. Only the all-entry app displayed `manuals/`, and each second open replaced its list with the same two rows. The earlier builder accepted the all-entry sibling under a regular-file goal. The new builder refused that override and an underspecified request before lookup. It also refused an unqualified effect and crossed source before compilation. [Programs, visible rows and replay](evidence/v5-h4/desktop-reader-effect-selection.json)

The ordinary structured desktop builder now connects an exact JSON reader to a prerequisite-to-layers transform on `1822836c`. Two builds from an authored goal produced identical executables. Each displayed four stages for the first public plan and two for the second, then showed “Dependency cycle” and kept the second plan visible. The separate English attempt stopped at the ACE word limit before catalog lookup. [Work planner executable, refusal controls and replay](evidence/v5-h4/desktop-work-planner.json)

The isolated parts explorer admits graph edges and a selection-dependent query. Its reader-only app uses `x02/named_sets` and passes 11 window observations covering edge rows, value-only choices, ASCII name validation, reset and rollback. The full goal makes two exact lookups per build. Its checked gap binds the selected name and reverse edge columns to the qualified reader, with zero qualified `reachable_nodes` matches and zero compilation. Both catalogs register the raw operation. The planner reproduces the frozen cycle rollback score. [Graph reader, query gap and replay](evidence/v5-h4/parts-impact-graph.json)

A subsequent isolated English trial carried all seven work-planner clauses from Quick into the same Guided draft in both paragraph layouts. The JSON task-to-prerequisites map remained visibly unresolved because the available Guided profile serves file-to-file goals. Saving and reopening preserved every quote. Approval, export and build stayed blocked. [Guided draft and replay](evidence/v5-h4/english-work-planner.json)

The isolated desktop profile then carried eight cited answers and seven explicit clause confirmations through save, reopen and approval. The ordinary CLI built the actual Qt export on `1822836c`. Both layouts produced the same executable and passed the two public plan opens and cycle rollback. Skip and a conflicting cycle requirement kept approval blocked. [Guided work planner and replay](evidence/v5-h4/guided-work-planner.json)

Guided desktop lowering now joins cited reader, transform, display and update choices for both the ZIP checker and the planner. Both ZIP opens matched the public rows. Lowering the bound from 12 bytes to 8 changed exactly the two 12-byte flags. The planner reproduced its earlier executable and cycle rollback, and a crossed composition refused before export. [Composition evidence and replay](evidence/v5-h4/guided-file-composition.json)

The same Guided window can now build an approved desktop draft through the pinned native CLI. Two repeats produced the previous ZIP and planner executables and matched their public window checks. The unresolved draft started zero jobs, a wrong catalog pin refused before native construction, and the existing file-goal Build reproduced its executable and passed 13 cases. [Desktop Build handoff, controls and replay](evidence/v5-h4/guided-desktop-build.json)

The ZIP checker now publishes a reopenable H3a project. In two scripted replays, the reopened feedback selected and confirmed an 8-byte display limit. The child matched the clean 8-byte executable and both archive displays, and its parent remained runnable from history. Cancellation started zero jobs. The planner retained both successful opens and cycle rollback, and the file control passed 13/13. [Desktop review and revision evidence](evidence/v5-h4/desktop-project-revision.json)

The desktop return readback binds Calculate to job-dAGlaf, its original decision and the returned successor selection. The unchanged successor retry selected byte length and checksum, then stopped on code-point intake before compilation. A separate Calculate-only build matched the seven pinned seed-zero checksums on both record lists. [Readback, per-action results and replay](evidence/v5-h4/desktop-calculate-return.json)

The unattended consumer now derives both producer jobs from the pinned duplicate return. Pickup verified both proofs, retained both job links and ran one ordinary retry of the unchanged full specification. Restart, proof reordering and the equivalent single-proof return reused the saved result. A changed second proof refused before retry. Calculate selected `line_xxh32`, and Count remained at intake with zero compilation. [Pickup ledger, report and replay](evidence/v5-h4/desktop-return-pickup.json)

Two interrupted pickups each recovered their single native job after the worker exited and before the reply save. Both results matched the clean action outcomes and retained both producer links. Restart and equivalent input started zero jobs. Missing, conflicting and ambiguous artifacts left the claims open. [Recovery ledger and replay](evidence/v5-h4/desktop-retry-recovery.json)

Desktop pickup now consumes the pinned Miner status directly. In two matching replays the checksum and duplicate statuses shared one retry and retained both producer proofs after restart. Both F3 statuses kept their recorded open dispositions with zero dispatches. Altered status and crossed producer evidence refused before a claim. [Status pins, replay and scorecards](evidence/v5-h4/desktop-status-pickup.json)

The registered singleton proof now delivers the unchanged two-action Record inspector through status pickup. Measure and Calculate matched both public record lists in one window. Restart reused the verified app, and crossed verifier or action evidence refused before launch. The separate Count control still blocks the three-action build at intake. [Executable, public score and replay](evidence/v5-h4/desktop-inspector-status-delivery.json)

An isolated vocabulary adds the code-point role and unit for the unchanged three-action desktop goal. Count moves from intake to catalog review with zero eligible bindings in a complete lookup. The checked batch retains the original Count identity and both sibling selections. The H5b decomposition witness distinguishes three bytes, two code points and one grapheme. [Vocabulary pins, checked batch and replay](evidence/v5-h4/desktop-code-point-vocabulary.json)

### H5a inline sentence routing trial

An isolated worker uses the existing ICU boundaries to route single-line requests with multiple sentences through paragraph intake. It passes the original request bytes to the handler. The unchanged ballast request and a control with five spaces replaced by line breaks each accounted for all six sentence spans and 422 visible bytes. Their per-sentence results matched exactly. Five sentences reached the 128-reading limit and the remaining sentence had eight readings with no supported interpretation. Grounding sentence one stopped on the unsupported `_build_v_1` concept. The worker returned a diagnostic without a complete goal or a ballast program.

The unchanged and trial workers kept the known single-sentence calculator on its ordinary route and emitted identical specifications and source. The Clang linker hit the same 1 MiB file-size limit in both arms. The routing patch stays isolated and the default installation stays on its verified binaries. No catalog comparison ran. [Patch, per-sentence receipt and replay](evidence/v5-h5a/inline-sentence-routing.json)

### H5a creation intent trial

The stream branch trace confirmed five refusals of leading `_build_v_1`. The verb appears in `CREATE` and is absent from `STREAM_WORDS`. With an isolated rule for a creation verb at the start of the source span, “Make a program to sum numbers” and “Build a program to sum numbers” grounded to identical numeric-stream goals. Negated and declarative uses still refused. The three supported arms produced identical regular executables. Each returned 5 for 3, 4 and −2 in a separate sandboxed check. Ordinary CLI delivery still failed when linking the sanitizer build hit the 1 MiB file limit.

The unchanged ballast request still accounted for all six spans. The first sentence exhausted 128 readings with `_file_n_of` as the unsupported concept. The other five sentence results matched the routing trial. The worker returned no whole goal and emitted no ballast program. Default binaries and catalogs stay on their existing pins. [Scoped patch, branch trace and replay](evidence/v5-h5a/creation-intent.json)

### H5a file goal representation boundary

The unmodified native worker grounded “Make a program to count numbers” to the schema-1 stream contract. Its stream validator passed 74 cases. The pinned executable counted the same four newline-delimited numbers from stdin or one input path and printed `4` to stdout. In single-path tests it refused valid JSON arrays as nondecimal lines, accepted decimal text and refused the signed 64-bit endpoints outside its ±1e15 input domain. The two-path witness refused the extra argument and preserved the destination. The file-task scorer ran all 13 cases with the same usage refusal, zero of five valid cases passing and zero files written. The eight nonzero exits matched the rejection oracle before any input parsing.

The ordinary native CLI refused the unchanged typed file goal with `Unknown field: version`. It falls through to `Program`, whose schema lacks the `unllm.semantic-task/1` envelope. The dedicated typed goal carries JSON media types, the integer sequence and a unitless singleton count. Its selected reader enforces strict signed 64-bit JSON tokens, the writer supplies the array envelope, and its emitter supplies the two-path CLI ABI. The previous 13/13 public receipt for that staged build was reused. The smallest proposed route is explicit dispatch for a confirmed typed file goal, with qualified domain and destination checks before emission. [Pinned native count, contrast and provenance](evidence/v5-h5a/file-representation.json)

### H5a opt-in confirmed file goal

An isolated native worker dispatched the unchanged confirmed file goal from `--spec` to the existing typed builder. It forwarded the original file bytes in both arms. The pinned live catalog returned `no_qualified_provider` with zero cases executed. On the staged catalog, the worker resolved the goal, checked the exact reader and detached destination evidence before invoking the build, and matched the emitting plan to those endpoints. Its executable, source and all 13 public verdicts matched the earlier typed build. Five cases wrote their expected singleton JSON arrays and eight invalid inputs returned application errors. None returned a usage refusal.

Unconfirmed admission and a wrong catalog pin stopped before calling the builder. With the opt-in unset, the native CLI still refused the typed envelope, and the existing stream count passed 74 checks with the bridge enabled. The private default catalog capture still refused the staged status. The comparison measures structured intake against explicit pins under the frozen GCC 15 and behavior budgets. English delivery and independent transfer keep their separate results. [Prototype, matched receipt and replay](evidence/v5-h5a/confirmed-file-goal-bridge.json)

### H5a exact reader connector check

The original opt-in bridge accepted a local, repinned catalog with a renamed reader connector. The connector kept the same provider, callable, ports and header. Its selected identifier changed, and the executable matched the genuine catalog byte for byte. The existing behavior checks could therefore agree even when the selected connector identity fell outside the reviewed batch.

The isolated worker now joins the selected reader contract to the independently pinned miner registry and checks the exact connector ID and row digest against the approved named binding. The renamed control reached resolution and stopped with `Unapproved reader connector identity` before the builder's emitting call. The genuine catalog still passed all 13 public two-path cases with the same executable. This is structured intake on the public goal. The default install and live catalog remain on their previous pins. [Control, approval pins and replay](evidence/v5-h5a/reader-connector-audit.json)

### H5b guided review and file-goal export

The Qt builder at `02206a0` displayed the unchanged public request and R1. The transport draft wrapped the frozen typed task without changing its goal or obligation. Citation review located R1 and the native profile gate produced the only review blocker, `No supported native goal profile selected`. Both buttons stayed disabled. Submitting a matching review digest and explicit approval to the same backend also returned `blocked` without an export. The supported draft control explicitly approved and exported through the same Qt widgets in both runs. The keyboard suite passed with its two existing offscreen focus expectations.

The catalog browser independently refused the pinned additive stage at its manifest status check. Both runs produced identical draft review and widget observations. No file goal reached the CLI, and zero of the 13 public cases ran in this trial. The prior 13/13 result came from direct structured intake. The next H5b checkpoint can test review and lossless export of the existing file-goal envelope, with pinned additive catalog discovery checked alongside it. [Guided and Expert receipt and replay](evidence/v5-h5b/file-goal-review-export.json)

### H5b Expert review to build

An isolated Qt revision dispatches `unllm.semantic-task/1` through the typed builder's shared envelope, port and obligation validation. Draft review requires matching obligation identities and retains citation review and explicit approval. The real widget exported the prior transport draft after approval. Its canonical goal and R1 matched the freeze, and the audited CLI forwarded the export bytes unchanged. The pinned additive stage produced the same program as direct structured intake. All 13 public cases passed in each of two runs under the frozen GCC 15 and offline limits.

An edit changed the review digest and disabled export until renewed approval. Submitting the old approval to the review backend returned `invalid_approval`. A mismatched obligation blocked review even with exact field links. The existing supported Qt export, all five selected CTests and their 43 public draft CLI cases passed. Additive catalog browsing remains a separate gate. [Expert receipt, patch pin and replay](evidence/v5-h5b/expert-file-goal-build.json)

### H5b discovery in pinned local additive catalogs

The isolated shared discovery backend reads the pinned category projection and joins memberships to qualified row and class contracts. The Qt widget showed the same exact reader under `files_storage` on `cb664994` and `e36d8bf5`. Only the pair showed the counter under `algorithms`. Both matched the existing category readback. The excluded raw `threshold_rows` binding stayed out while its qualified `threshold_keys` sibling remained visible.

Using the other catalog's manifest pin cleared the widget and returned a digest mismatch. Restoring the correct pin restored the results and preserved the draft's approval state. The widget receipts matched on repeat. The catalog and keyboard CTests and all 43 frozen public CLI replays passed. Separate release capture refused both additive packages. This checkpoint reuses the previous 13-case Expert score. [Paired receipt, patch pin and replay](evidence/v5-h5b/additive-catalog-discovery.json)

### H5b Guided review from request text

From the unchanged public text, the isolated Qt and CLI entry points used existing sentence and word boundaries to draft six unresolved source spans. The widget retained the request and all citations. The text-only run offered zero questions, applied zero answers or manual goal edits, and blocked approval. No export or public case run followed. The replay kept the scoring goal and prior exports outside the intake sandbox.

Supplying only the existing semantic-task version in a diagnostic control still left no applicable question. The first missing field was `input_type`. The registry rejected an attempted `version` profile selector with `Unknown field: version`. It could ask and apply an explicit answer on the existing typed interval control. A registry-backed partial file goal and citation-to-field mapping are the next Guided interface to review. The prior Expert and browser scores retain their original scopes. [Text intake receipt, patch pin and replay](evidence/v5-h5b/guided-text-review.json)

### H5b Guided file questions with source citations

The isolated Qt flow opened the public request as text and let the user choose a file task. A local registry fragment supplied eight selectable input and output fields. The replay chose a cited source span and an explicit answer through the same Qt controls for each field. This recorded JSON media types, integer values, sequence and singleton shapes, and a unitless item count. Each answer mapped its own field obligation and left the original source obligation open. Skipping the first question left the field unresolved and approval blocked.

After all eight fields were answered, review still required confirmed coverage of the original source obligations. In particular the strict signed 64-bit literal and malformed-input policy remained open. The existing validator refused an explicit input-domain control with `Unknown field: domain`. The replay kept the scoring goal hidden and produced no export or public case run. The previous Expert score still applies to its separate typed entry. Both runs matched at every question and answer snapshot. All six CTests and 43 existing public CLI replays passed. [Field transcript, blocker and replay](evidence/v5-h5b/guided-file-questions.json)

### H5b Guided strict input domain through delivery

The isolated text replay added one typed question for the strict JSON int64 domain. Nine cited answers populated the file fields. Six further explicit source confirmations associated the original clauses with the reviewed facts. A run with the rejection clause still open refused approval. When all six were confirmed, the real Qt export carried the strict domain and obligation links for both the integer format and rejection requirements. The script exposed the frozen expected goal only at scoring.

The audited CLI received the exact Qt export. The resolver joined the requested domain to the selected connector and checked 22 direct and 44 ordinary archived reader observations. Removing the domain broke the exact draft field links and independently failed the admitted-export check. Removing the integration evidence from a repinned private package returned `missing_evidence`. Neither CLI control reached the build. Both genuine runs delivered all 13 public checks and reproduced the previous executable. The trial provides one operator-assisted Guided delivery with no manual goal-file edits. [Source confirmations, control traces and replay](evidence/v5-h5b/guided-domain-delivery.json)

### H5b source review in one Qt session

The Guided widget now offers each pending cited clause and the facts already answered in the current draft. A single Qt session imported the public text, recorded nine cited answers, reviewed the six source clauses and exported the goal after approval. The scripted user selected the facts in the dialog. Leaving the rejection clause unresolved preserved the draft bytes and blocked approval.

Changing the output-unit answer after approval reopened its linked clause and disabled export. Restoring the original answer still required reconfirmation and a new approval. The real Qt export matched the prior strict-domain goal byte for byte. The audited CLI received those bytes and the existing scorer passed all 13 public cases in both runs. Six CTests and 43 prior public CLI checks also passed. The result is scoped to one scripted public task. [Qt action transcript, refusal controls and replay](evidence/v5-h5b/qt-source-review-delivery.json)

### H5b frozen LF file comparison

The same public request asked for a JSON array of byte lengths from LF-delimited text, in input order and excluding the separators. The comparison pinned the product, catalog, builder and budgets. Native intake stopped at the ACE enumeration limit before reading the catalog. Guided review recorded eight cited answers and confirmed the output clause. LF framing and separator exclusion stayed open and blocked approval. Expert intake supplied the representable typed goal and resolved `byte_lengths`, then refused `read_lines` because the catalog had no exact qualified reader contract.

Each mode delivered zero of one task and emitted no program. The ten case checks did not run in the mode arms. A separate run of the archived reader, transform and writer passed all ten checks, including the multibyte witness and the expected partial-write behavior under a file limit. A shared runner takes request, Guided actions, Expert goal and oracle as separate inputs. The run required one authored Guided action list and one typed Expert goal. It used no task-specific code or model calls. [Matched scorecard, artifact pins and replay](evidence/v5-h5b/lf-mode-comparison.json)

### H5b LF record requirements through typed resolution

An isolated replay added two descriptors for LF framing and separator exclusion. Guided used ten cited answers and three source confirmations. Expert supplied explicit field links. Both Qt paths required approval and exported the same typed fields. The original LF and exclusion clauses remained linked in both exports. Leaving the exclusion clause pending blocked Qt approval. Relinking it after confirmation also blocked approval. Deleting either value at the resolver failed, as did removing the separator value with its linked obligations.

The CLI received the actual export bytes in both arms. Resolution found `byte_lengths` and stopped at the exact `x09/read_lines` contract. The frozen catalog has `x09/sort_lines`. The detached reader evidence matches the header and remains outside selection. The archived scorer control passed ten cases separately. Its CR before LF counted as one byte and its unterminated `end` counted as three. Both modes stopped before build. Six CTests and 43 public CLI regressions passed. [Paired receipt, controls and replay](evidence/v5-h5b/record-framing.json)

### H5b offline review of exact reader claims

A C++ verifier joined each saved export to the same detached reader by logical binding ID, raw binding digest and contract digest. Six distinct archived observations support the two explicit fixture claims. Substituting the same-component `sort_lines` row or either of its digests failed. A missing separator claim and a witness set without LF both failed. The verifier rechecked archived observations against a byte splitter.

The frozen package exposes `x09/sort_lines` through the compatibility view and has zero qualified exact `read_lines` rows. Its contract schema supplies claim status, prose and evidence references. A reviewed typed attachment linking each framing value to witnesses on the exact binding is still needed. The fixture supplies those fields for the producer to review. Both ordinary CLI exports reproduced their prior `missing_evidence` decisions before build. [Fixture, ordinary readback and replay](evidence/v5-h5b/framing-claim-review.json)

### H5b resolve-only consumption of the typed input attachment

The saved Guided numeric export selected the integer count transform in a disposable producer package. The consumer checked the external connector approval, joined `read_json_integer_array_input` to the named reader, and matched the attachment's logical ID, raw row and contract pins against the exact compatibility projection. The ten named cases are a subset of the original strict-domain evidence. The resolver still checked all 22 direct case records and 44 count-consumer observations. Removing the unlisted `truncated` case caused a fingerprint refusal.

The resolve-only review also refused a missing interface, missing record, swapped row digest and unapproved same-header connector. Both saved LF exports still lacked an exact qualified reader on the trial and its parent. The unchanged app rejected the disposable status before resolver invocation, and the isolated builder rejected build mode. [Matched decisions, authority pins and replay](evidence/v5-h5b/input-claim-consumer.json)

### H5b exact LF reader delivery in the local CLI

The producer's isolated LF package supplies the detached `x09/read_lines` contract and package-relative witnesses for framing and separator exclusion. The consumer reuses the exact binding join, verifies the reader's logical ID, raw row and contract, and checks six distinct cases against 18 stored direct and ordinary observations. The CLI independently matches the resolved reader to the exact raw endpoint and verifies the existing writer before building. The trial build accepts the explicit authority pin for this catalog.

Both saved Qt exports reached `read_lines → byte_lengths → write_numbers` with their bytes unchanged. They emitted the same executable and scored ten of ten frozen cases each. The multibyte, CR and unterminated-tail example returned `[3,1,2,4,0,3]`. A `sort_lines` claim substitution and a witness set without separator evidence stopped before construction. The default CLI and builder still refused the disposable catalog. The numeric attachment decision matched its prior receipt. The automated run contributes delivery evidence. The post-delivery feedback and acceptance test in §7.1a.2 awaits a tester. [Evidence, retained program and replay](evidence/v5-h5b/lf-delivery.json)

### H5b post-delivery review ready for a tester

The isolated Qt builder opens an H3a project seeded from the retained LF delivery. The file-goal artifact profile verifies the delivered goal, plan, sources, executable and score. The review dialog runs a chosen example in a private directory and shows the result. **Yes** records acceptance against the exact revision and tried build. **No** collects a bug report or confirmed change and stages an H3a request linked to the parent revision, approved requirements and trial. Reopening restores that version's records.

The scripted UI reopened a trial and bug report, published a child through H3a, and verified that it required a fresh trial and response even with identical executable bytes. The prior build and acceptance remained available. Six Qt and citation suites, 43 saved CLI checks and nine legacy publication file checks passed. The tester launcher uses a separate clean project. The actual bug, failing-then-passing regression and tester acceptance remain open. [Handoff, launch instructions and scripted evidence](evidence/v5-h5b/user-feedback-handoff.json)

### H5b review offered by the creation window

The opt-in Guided build action starts the existing isolated CLI, runs the frozen behavior checks and passes the verified file delivery to H3a publication. The creation window verifies the published revision against the approved goal and opens its existing review dialog. Try is available immediately. Answering requires a trial.

A fresh Guided replay from the public LF request preserved all ten answers, three source confirmations and the exact approved goal. The resulting build passed ten checks. The scripted user dismissed the automatic offer and the project had zero trial or response records. Export alone left the workspace empty. A separate compiler-failure arm reached the compiler and produced neither a verified project nor a feedback offer. All six protected Qt suites and 43 CLI replays passed. The earlier tester project and launcher kept their pins. [Creation replay and controls](evidence/v5-h5b/creation-review-handoff.json)

### H5b failed-write revision and retest

The evaluator reported that a short write replaced a 17-byte result with eight bytes of partial JSON. A fresh Guided project reproduced that result at exit 1. The scripted Qt replay submitted the evaluator's report through **No** and linked the trial to the H3a revision request. Codex supplied the application driver repair. It writes to a temporary sibling and publishes the result after the same provider reports success. H3a verified and published the repair as a new version and retained the original executable.

The parent passed 8/11 revised checks and the child passed 11/11. All eight unaffected frozen checks matched. The two other frozen checks recorded partial output under a file cap. The revised expectations require a missing result to stay absent and a previous result to keep its bytes. The automated Qt retest reopened the repaired revision with all 17 bytes intact. A fresh repeat reproduced the four scores and the repaired binary. Six protected Qt suites passed. The retest and explicit response from the tester remain open. [Evidence and tester handoff](evidence/v5-h5b/failed-write-revision.json)

### H5b confirmed revision through the file builder

In a fresh H3a project, the Guided file delivery worker built the frozen approved goal and preserved its original output behavior. A scripted Qt session staged the evaluator's report. An explicitly confirmed edit added a request-linked output obligation to the copied goal. The worker passed that goal to the same typed CLI, which selected the tested output driver and compiled both versions with the same GCC 15 command and provider chain. The scorer ran before H3a published the child.

The matched replay reproduced the frozen parent and the earlier repair's executable digests. The child passed 11/11, retained eight unaffected frozen results, and preserved all 17 bytes on a scripted Qt retest. An unconfirmed edit stopped before the CLI. A policy with its obligation link removed stopped before compilation. A fresh project repeated the verdicts, and six protected Qt suites passed. The existing tester project remains available for personal acceptance. [Evidence and replay](evidence/v5-h5b/file-goal-revision-build.json)

### H5b Qt confirmation and verified revision handoff

The version review dialog offers the supported file-output change after a tester saves feedback. The tester selects a saved report and explicitly chooses the policy in plain language. Closing the confirmation keeps the parent current and leaves the report available. Confirming creates one edit tied to the exact report, then runs the pinned file build and scorer. The same dialog verifies the published child and offers it for a fresh trial.

The scripted replay reproduced the 8-byte parent failure, confirmed the change through the actual widget and retested the verified child with all 17 bytes preserved. The child passed 11/11, and a fresh project repeated the scores and executable pins. Six protected Qt suites passed. A separate tester project starts at the original release with no scripted feedback. Personal acceptance remains open. [Evidence and tester instructions](evidence/v5-h5b/qt-revision-handoff.json)

### H5b S5 Guided draft parity after edit and reopen

The same native replay compared fresh and edited Guided drafts for the public LF byte-length and JSON integer-count requests. Each edited arm temporarily changed a confirmed output unit, saved the blocked draft, and reopened it in a separate Qt process. Restoring the original value still required the affected source clause to be confirmed again. The fresh review's approval token refused against the resumed review.

Both exported goals matched the fresh arm and the prior public goal bytes. Final unresolved clauses, question IDs and approval eligibility matched. Two extra guidance revisions account for the changed review and question digests. A fresh replay reproduced both scorecards. The product invalidates the affected links selectively and recomputes validation and guidance from the full draft. A comparison with dependency-aware incremental evaluation remains open. [Two-task scorecard and replay](evidence/v5-h5b/s5-guided-draft-parity.json)

### H5b S5 incremental applicability after a Guided answer

The isolated Qt edit path reuses question checks when the registry-declared profile, target or conditional input field still matches its previous value. Open, reopen and source reconfirmation exercised the full-evaluation fallback. Draft review and approval still validate the complete snapshot. In the conditional control, changing sum to list removed the transform question. Changing back reopened it with the old answer shown for context and required explicit submission before approval.

Twelve matched repeats agreed on the intermediate questions, unresolved or stale answers, approval eligibility and canonical exports. The incremental arm recomputed 312 and reused 1,428 of 1,740 applicability checks. The full-to-incremental median update times were 35.65 to 35.38 ms for LF, 35.34 to 35.16 ms for JSON and 7.75 to 7.86 ms for the conditional control. These timings leave a speedup unestablished. Six protected Qt suites passed. [Per-event measurements and replay](evidence/v5-h5b/s5-incremental-applicability.json)

### H5b S5 registry scale at the supported bound

Twenty matched trials per size replayed the fixed LF edit at 15, 24 and 32 descriptors. The added rows were synthetic stress data for an unrelated program profile. Both modes reproduced the frozen question IDs, approval eligibility, saved draft states and approved goal. Each warm event used 33 applicability checks. The incremental path recomputed five and reused 28 at each size. The CLI rejected the 33-row control at the registry bound.

The combined edit and restore p95 values for full and incremental evaluation were 8.93 and 33.16 ms at 15 rows, 9.94 and 35.31 ms at 24, and 9.97 and 10.02 ms at 32. The slowest observed update was 42.31 ms, below the provisional 200 ms target. Peak lifetime RSS stayed under 98 MiB per Qt child. Separate direct calls measured p95 at or below 0.182 ms for registry validation and index construction and 0.338 ms for draft review. The supported-size results give no latency reason to tune these stages. [Evidence and replay](evidence/v5-h5b/s5-registry-scale.json)

### H5b S4 discovery interface witness

The flat browse exposed 29 application cards on pinned catalog `e36d8bf5`. Explicit labels found the expected text-processing and integer-records cards, and three separate searches found the qualified capabilities in their technical categories. Passing either full public request as the browse query returned zero category cards. Browse and direct question guidance matched in all three cases. The custom no-match case preserved all six requirements, asked the cadence question and kept approval blocked after the answer.

The current browser takes a lexical selection and displays the returned cards. The backend read the pinned SQLite projection and matched terms in memory. The CLI attached question guidance calculated independently of the browse result. The matched S4 comparison stops at the request-ranked application category and Guided context boundary. Adaptive question recall and matched interaction p95 await that interface. Two replays matched. [Witness and replay](evidence/v5-h5b/s4-discovery-interface.json)

### H5b S4 reviewed category-to-question relationship

Catalog `e36d8bf5` contains the expected application memberships for byte lengths, the integer-array reader and the counter. The existing reviewed sidecar passes for the literal prefix parameter on its original generation. The current consumer rejects that sidecar on `e36d8bf5`, rejects a category field in the legacy schema, and rejects both exact file-question probes at the role-parameter scope check. Category cards and direct guidance remain available after refusal. The custom no-match case retains all six requirements and approval stays blocked after the cadence answer.

The present handoff stops at an evidence-backed relation from application category to an applicable question descriptor on the exact catalog and registry. Main H5b owns the relation and Guided consumer contract. Brick miner owns the reviewed catalog projection. Two read-only replays matched. [Witness and owner handoff](evidence/v5-h5b/s4-reviewed-category-relationship.json)

### H5b S4 category-question consumer trial

The isolated Guided widget surfaced the LF output-unit and JSON input-domain questions only after explicit category confirmation. A cited clause was still required to open either question. Switching or declining cleared the suggestion. Twenty invalid records were refused. Both saved drafts stayed byte-identical through the category actions and both approvals stayed blocked. Two replays agreed on every verdict, including the historical prefix control and six protected suites. The relationship fixtures used verified catalog memberships and test-only review findings. The producer still needs to supply reviewed relationships for the pinned generation. Request ranking and the matched S4 metrics remain unmeasured. [Consumer, format and replay](evidence/v5-h5b/s4-category-question-consumer.json)

### H5b S4 request-ranked application cards

The isolated widget ranked text processing second for LF and integer records first for JSON. The flat application list put them at 28 and 17. The first LF suggestion was the integer reader, whose terms matched across the text input and JSON output clauses. The custom draft received no suggestions and preserved all six requirements and its cadence question. Browse-all matched the flat arm. Every saved draft and approval state agreed across arms.

At this catalog size, warm offscreen p95 for the first view ranged from 57 to 64 ms for ranking and 65 to 72 ms for flat browse across the two replays. All six protected suites passed in both. These timings cover the widget's first view. Real reviewed question links, matched question relevance and larger catalog sizes remain open. [Rankings, timings and replay](evidence/v5-h5b/s4-request-ranking.json)

### H5b S4 matched widget comparison with reviewed links

On the pinned catalog, the LF first suggestion produced no contextual advice. Explicitly choosing Text processing at rank 2 surfaced the output-unit question. The JSON first suggestion surfaced the input-domain question, supported by ten external observations. Both arms kept all material questions accessible and emitted zero irrelevant contextual prompts. LF kept the same extra selectable input-domain field in both menus. The custom draft retained six requirements and its ordinary cadence question. Switching or declining cleared the reviewed advice. Drafts stayed byte-identical through the category controls and matched across arms after an explicit answer.

From Browse through question readiness, the two offscreen replays measured p95 ranges of 151–153 ms flat versus 97–100 ms ranked for LF and 149–153 ms flat versus about 98 ms ranked for JSON. For custom the ranges were 69–70 ms and 60–67 ms. The script supplied the intended category and question choices. All six protected suites passed in both runs. The LF first-choice error is the next ranking target. [Matched scorecards and replay](evidence/v5-h5b/s4-matched-widget.json)

### H5b S4 clause-scoped ranking

The candidate ranks Text processing first on both LF requests and preserves Integer records first on both JSON-input requests. The original LF first card now offers the reviewed output-unit question. The LF-input format control stops surfacing the JSON input-domain question on the first card. Integer records still appears second on both LF requests. Its evidence on the format control is the JSON output sentence. Both rankers preserve the custom draft, all accessible material questions and blocked approval.

The paired control froze both requests, their independent category oracle and exact catalog memberships before editing. The two replays reverse ranker order and reproduce all choices, drafts and evidence spans. Ranked Browse-to-question p95 shifted by less than 3 ms in each matched case and replay. All six protected suites passed for each ranker in each replay. [Comparison and span evidence](evidence/v5-h5b/s4-clause-ranking.json)

### H5b S4 role-aware ranking across all offered cards

Candidate source and product binaries were pinned before opening the four independently authored same-sentence requests. Both rankers held 4/4 first choices on the old file requests. Across all offered old cards, irrelevant advice fell from one to zero. On the fresh set it fell from two to zero while correct first choices dropped from 2/4 to 1/4. The output-first JSON-input request lost Integer records and its reviewed input-domain question. Both rankers missed the expected and credible alternate string-count categories on two new requests.

Every offered card was confirmed from a fresh draft. Advice stayed advisory, the custom path kept six requirements and the cadence question, and approval stayed blocked. Two replays reproduced the verdicts and spans and passed six protected suites per ranker. First-action p95 ranged from 58 to 71 ms for clause scope and 59 to 71 ms for role scope on the old set, and 64 to 70 ms versus 61 to 69 ms on the fresh set. The clause-scoped ranker remains the comparison baseline. [All-card evidence and replay](evidence/v5-h5b/s4-role-ranking.json)

### H5b S4 indexed category discovery

The indexed widget joined 186 hits from the pinned compatibility, exact-binding and category-alias packs across nine known requests. Both arms offered identical cards and advice. First choice stayed 4/4 on the original file requests and 2/4 on the previously independent requests. Custom retained its six requirements and cadence question. A changed index segment made indexed discovery refuse while the clause response stayed byte-identical. A synthetic zero-hit shortlist still surfaced the exact `unique_lines` binding.

Indexed first-action p95 increased by 11–22 ms across the eight file requests and two replays. Custom timing varied more. All six protected suites passed per arm and replay. This is a comparison at one catalog size, with a verified index copy opened per interaction. [Indexed hit traces, timings and replay](evidence/v5-h5b/s4-indexed-ranking.json)

### H5b S3 intake-to-delivery comparison

The matched runner exercises Quick, targeted confirmation, Guided and Expert on the frozen LF line-length and JSON integer-count requests. Quick and targeted confirmation stopped before catalog-dependent construction on both requests. The targeted calculator control still asked for confirmation. Guided recorded ten field answers and three source confirmations for LF, and nine field answers and six source confirmations for JSON. Only the JSON browser offered the reviewed input-domain question. The LF browser refused the disposable package layout, so the Guided replay continued with explicit file-field selection on the same package.

Guided and Expert each delivered 10/10 LF and 13/13 JSON checks. The corresponding Guided and Expert executable hashes matched. The hand-authored JSON Expert draft was approved with eight of nine intent fields. It omitted the explicit strict input-domain requirement, and the chosen reader supplied that behavior. The independent scorecard keeps that incomplete approval visible. Two measured replays agreed on programs, behavior and blocker stages, with both LF targeted parser diagnostics preserved. All six protected Qt suites passed. [Inputs, traces and replay](evidence/v5-h5b/s3-intake-delivery.json)

### H5b Guided LF discovery to delivery

The isolated browser uses the exact parent category projection of trial catalog `0a744907` after an explicit authority check. Preflight verifies all ten category-fact files and 33 pack files in both the trial and parent `e36d8bf5`. The live window joins the miner's reviewed link to the unchanged SQLite member and exact question registry. Selecting the **text processing** card explicitly offers `file.output.unit`. The existing answers, source confirmations and approval are still required.

The same Guided window builds the exact approved goal through the existing file worker. Both runs match 10/10 intent fields and 10/10 behavior cases and retain the previous executable digest. Wrong catalog and authority pins refuse browsing. A wrong link pin withholds advice. The default browser and CLI refuse the trial, and all controls start zero builds. Eight protected suites passed. All choices are scripted development evidence. [Evidence and replay](evidence/v5-h5b/lf-discovery-delivery.json)

### H5b Guided caption length contrast

The frozen byte and Unicode code-point requests start in separate Guided sessions on `a000206` with trial catalog `0a744907`. Neither ranked list contains **text processing**. Ordinary search finds the card, and explicit selection offers `file.output.unit` for both requests.

The byte goal records `record_byte_length` and `byte`. Its verified program passes all five public cases. The code-point unit menu offers No unit and Bytes. The scripted skip leaves the exact code-point clause open. Approval remains blocked, with zero builds and zero behavior cases executed on that arm. The already observed byte outputs differ from the code-point expectations on two witnesses. Two non-timing scorecards match. [Evidence and replay](evidence/v5-h5b/guided-length-contrast.json)

### H5b Guided code-point intent and resolver gap

An isolated question registry lets the reviewer choose per-record Unicode code-point length and its unit. The old reviewed category link refuses the new registry pin. Both explicit choices cite S4, survive a byte-identical save and reopen, and enter the ordinary resolver in the exact approved export. Skipping the unit in the same registry leaves S4 open and blocks approval and delivery.

The direct `strings` → `integers` lookup considered `line_xxh32`, `byte_lengths` and `item_count` and found zero eligible bindings. The CLI returned `incompatible`. The typed diagnostic command produced a verified `unsupported_semantics` gap for the unrecognized output role and unit before planning or compilation. The byte control retained its executable digest and passed 5/5. Two scripted replays and their gap receipts matched. [Evidence, replay and public handoff](evidence/v5-h5b/code-point-intent-gap.json)

### H5b checked Guided vocabulary refusal

The isolated Guided worker writes and checks the capability-gap receipt from the single original resolver decision. The retained failure record pins the exact approved goal, catalog, CLI reply and gap. Qt checks those artifacts and shows the unrecognized code-point role and unit, the exact S4 source clause and the saved receipt location.

Two replays match. The code-point arm performs one lookup and stops before planning or compilation. The gap is byte-identical to the previous receipt and keeps `mining_authorized: false`. A wrong goal pin refuses. The byte control passes 5/5, Skip stays blocked and the reviewed-link pin control passes. Six protected Qt and citation suites pass. [Evidence and replay](evidence/v5-h5b/guided-gap-display.json)

### H5b Guided UTF-8 input premise

The scripted reviewer explicitly links promised well-formed UTF-8 to S1. The saved draft retains the quote, the approved goal retains the domain and obligation IDs, and the ordinary CLI preserves that premise in the lookup and checked gap. The plain-text control omits only the encoding qualifier from S1 and leaves encoding unspecified. Malformed-input behavior remains unspecified in both arms.

Two scorecards and both raw gap receipts match on repeat. Each code-point arm performs one lookup and reproduces the frozen unsupported-output diagnosis before planning or compilation. The byte control retains its executable hash and passes 5/5. Six protected Qt and citation suites pass. [Evidence, replay and miner handoff](evidence/v5-h5b/utf8-premise.json)

The independent return consumer reads both miner receipt pairs against the sealed gaps and catalog. Both readbacks repeat byte for byte as `recorded_open` and `returned_to_intake`. The typed task and S1 citation checks preserve the confirmed premise and the unspecified encoding in their respective arms. Both crossed returns fail the gap digest. Repinning either to the other gap still fails the typed goal and obligation check. [Return evidence and replay](evidence/v5-h5b/utf8-gap-return.json)

### H5b Guided direct-provider miss

With the frozen strict integer-array count goal, the parent Guided window shows the resolver status and saves no gap. The isolated worker classifies the reader-only catalog's complete direct lookup as `catalog_review` and checks its gap. Qt shows the missing provider, the confirmed output and S3. The receipt retains the exact approved goal and catalog and records `mining_authorized: false`. The process trace shows one lookup and zero planning or compilation.

On the paired catalog the same approval selects the JSON reader, integer count and JSON writer. It preserves the earlier executable hash and passes 13/13 public checks. Both scorecards repeat byte for byte. The code-point control retains its distinct intake diagnosis and original gap bytes. Six protected suites pass. [Evidence and replay](evidence/v5-h5b/guided-catalog-miss.json)

The two miner receipts reproduce the same open-gap readback against the reader-only origin. The independent inventory covers 110 rows with zero direct bindings, two input readers and one output writer. The original S2/S6 strict-domain obligations remain bound to the approved goal. The consumer refuses both the paired catalog with its genuine pin and a repinned receipt that labels the related text counter as a direct integer binding. The exact-goal 13/13 paired result carries forward from the delivery checkpoint. [Origin-catalog return evidence and replay](evidence/v5-h5b/guided-catalog-return.json)

Two recovery replays save the actual failed-session draft and close its window. A fresh Qt window in the same workspace opens that draft on the paired profile. The request, decisions and S2/S6 citations survive with zero re-entry. Reopening and reapproval start zero delivery workers. The explicit retry creates a distinct paired job for the byte-identical approved goal. It passes 13/13 and offers **Try this version**. The original reader-only evidence retains its hashes. The scripted observer dismisses the offer and leaves personal satisfaction open. [Recovery evidence and retained retry project](evidence/v5-h5b/guided-catalog-recovery.json)

Two Guided comparisons on `e36d8bf5` replay the original count request and a variant with one appended no-json-c clause. The original delivers the same approved goal and passes 13/13. Its link package list, compiler invocation and ELF dependency all confirm json-c. The restricted draft preserves S7 across save and reopen with the original six clauses mapped. The source review offers no typed package restriction and approval blocks with S7 unresolved. The restricted arm records zero exports, build workers and behavior cases. The separately pinned H2b closure trial uses a typed package policy supplied by its fixture. [Dependency comparison evidence and replay](evidence/v5-h5b/guided-dependency-restriction.json)

Two isolated Guided-to-builder replays add one source-confirmed package exclusion. S7 and its field citation survive save, reopen, explicit approval and ordinary delivery. The actual build reaches the H2b package closure check and refuses json-c before the compiler starts. The receipt includes the common project packages and the selected reader and writer declarations. A Qt6Platform control refuses through Qt6Core's transitive dependency. Skip keeps S7 open and starts no delivery worker. The unrestricted goal and executable match the prior control and pass 13/13 on the same catalog. Each blocked build has zero behavior cases and earns zero delivery credit. [Build package policy evidence and replay](evidence/v5-h5b/guided-build-package-policy.json)

Two further replays use the same product and catalog to exclude installed sqlite3, which is absent from the build's package closure. The cited approval persists byte for byte into the delivered revision, and the policy receipt records allowed. The emitted packages, compiler and linker invocations, ELF dependencies and loader readback omit sqlite3. The restricted and unrestricted builds produce the same executable and each passes 13/13. The refusal and Skip controls are reused from the preceding run, with the refusal quotes and diagnostics copied from the widget evidence. [Allowed package exclusion evidence and replay](evidence/v5-h5b/guided-build-package-allowed.json)

Two matched replays start with the same restricted request and expanded registry. The reviewed category link lets the scripted reviewer select **integer records** and surfaces the input-domain question. The widget still requires an S2 source and an explicit answer, and normal confirmation and approval govern export and build. The old link displays the registry mismatch diagnostic and gives no advice. Both arms preserve the S7 sqlite3 exclusion, reproduce the baseline draft, approved goal, package policy and executable, and pass 13/13 public cases per build. The producer bundle and catalog are pinned. [Category advice evidence and replay](evidence/v5-h5b/guided-build-package-advice.json)

### H5b Quick, Guided and Expert flow

Two matched Qt replays on unchanged `df092fd` validate a Quick-only sum and a reviewer-assisted LF delivery. Quick sum uses one native job and 74 validator launches. Trying the exact published version on the frozen stdin example returns `15`. The LF request reaches Quick's 128-reading limit and carries its original bytes into Guided after explicit continuation. Selecting **text processing** offers the reviewed output-unit question. Eight cited answers survive the switch to Expert byte for byte. The reviewer answers two more fields, confirms three source clauses and explicitly approves. The ordinary Build action in the same window passes 10/10 intent checks and 10/10 behavior checks with the pinned LF reader. The scorecard reuses the separately profiled Guided JSON 13/13 build with the cited sqlite3 exclusion.

The new arms share a local profile combining the pinned Quick CLI runtime and phase-specific caps with the LF bridge, catalog authority and scorer. The exact goals and executable identities are recorded per route. These are scripted development results. Personal testing remains deferred until V5 is complete. [Cross-mode evidence and replay](evidence/v5-h5b/cross-mode-flow.json)

### I4 and H5 first stream submission

Two fresh Qt workspaces on unchanged `df092fd` receive the same frozen English request to double whole numbers read from stdin and print them in reverse input order. On its first attempt Quick reaches the four-second ACE timeout while unpacking, before it produces a goal or starts a build. Ordinary Guided preserves the two exact source clauses. The scripted reviewer chooses Custom and supplies no answers because no applicable stream question appears. Approval and Build stay disabled. Both first outcomes use the pinned offline profile and record zero runtime model calls, published programs and behavior cases. [First-outcome evidence and replay](evidence/v5-i4/first-stream-submission.json)

### H5b Guided text sort

Two replays start from the same frozen English request and offer Text utilities first. The scripted reviewer finds and selects Text processing through search, observes its output-unit suggestion and enters eight cited field answers. The input-domain question offers only a strict JSON integer array for S2's ASCII and LF-terminated premise. Skipping it keeps S2 open. The ordering, duplicates and output LF clauses also stay open. The draft reopens byte for byte with approval, export and build disabled.

The local catalog has raw reader, sorter and writer rows. The earlier private T8 sort is separate planner evidence. This Guided trial stops before provider selection or emission and runs zero of the three frozen examples. [Evidence, public oracle and replay](evidence/v5-h5b/guided-text-sort.json)

An isolated follow-up adds separate cited choices for the ASCII premise and a terminating LF after each supplied record. Both survive save and reopen. Each single-premise control retains only its answer, including the ASCII-only control where the existing LF delimiter leaves termination unspecified. S4 ascending byte order is the first remaining open clause, with S5 duplicate preservation and S7 output LF also open. Two scorecards match with zero sort approvals, exports or builds.

The strict JSON control passes 13/13 and the UTF-8 control reproduces its exact goal and gap. The original pinned registry still receives reviewed category advice. The expanded registry gets the expected registry-pin refusal. Six protected suites pass. [Premise evidence and replay](evidence/v5-h5b/guided-sort-input-premises.json)

The isolated output-order follow-up uses the existing `ascii-bytewise` comparator and `ascending` direction. S4 stays open after the values are entered and maps only after review of both against the source. Skipping the direction leaves it absent and preserves the open S4 across reopen. Both arms retain the two S2 links. The confirmation arm reaches S5 duplicate preservation, and S7 output LF stays open. The two scorecards match with zero sort approvals, exports or builds. A separate resolver control requires reviewed order evidence and refuses a missing direction obligation. Six protected suites pass. [Output-order evidence and replay](evidence/v5-h5b/guided-sort-output-order.json)

S5 now maps to a separately confirmed output permutation requirement that preserves each record's count. Two Guided replays confirm it only after source review. Skip leaves S5 open. Both reopened drafts preserve S2 and S4 and keep S7 output LF unresolved, with approval and construction blocked. The existing multiset oracle accepts all three frozen expected outputs and rejects a sorted control where one apple is missing. This control uses file observations with zero program executions. Six protected suites pass. [Duplicate preservation evidence and replay](evidence/v5-h5b/guided-sort-duplicates.json)

S7 now records exactly one LF per output record, including the last, and zero bytes for an empty sequence. The saved draft preserves a separate S2 input termination premise and the earlier S4 and S5 citations. Skip leaves approval, export and build blocked. Both confirmation runs export the identical approved Qt goal and replay it through the ordinary local CLI on the pinned catalog. Resolution stops before provider selection with `missing_evidence` for record permutation. The byte comparison controls reject a missing final LF and a lone LF for an empty sequence. Zero behavior cases execute because the build emits no program. Six protected suites pass. [Output LF and ordinary build evidence](evidence/v5-h5b/guided-sort-output-lf.json)

Two opt-in lookups on that approved goal attach S5 only to the exact `x09/sort_lines` binding among 13 structurally compatible candidates. The resolver checks counts again in seven fixed and 121 bounded stored outputs. The missing review reproduces the original decision. Same-header substitution, altered witness bytes and a wrong authority scope refuse. The default release gate and the archived LF reader decision also reproduce. The resolver next requires reviewed output order evidence, and both sorter cardinalities remain unknown. No binding becomes eligible and no provider runs. [Permutation review evidence and replay](evidence/v5-h5b/guided-sort-permutation-resolve.json)

Two further opt-in lookups verify both cited S4 fields on that same sorter and preserve its S5 proof. Six fixed and 121 bounded stored outputs support the ASCII byte-order review, with one supplemental fixed case. A reordered duplicate-bearing output passes record counts and fails the ascending order check. The S5-only lookup reproduces without the order review. A same-header substitution, missing direction citation and wrong law refuse, as does the default entry for this package. The output framing gate remains open alongside both cardinalities. Zero bindings become eligible, and the trial records zero builds and provider executions. [Order review evidence and replay](evidence/v5-h5b/guided-sort-order-resolve.json)

Two resolve-only lookups apply sequence cardinality separately to the exact sorter's S1 input and S6 output. Each side has seven stored vector witnesses covering empty, singleton and longer collections. The miner's original readback reproduces byte for byte. Omitting either review leaves its side unknown, and omitting both produces the previous S4/S5 decision. The resolver refuses swapped directions or citations, substituted JSON reader evidence and an equal-count witness from the other side. Both raw catalog facts still report unknown. The exact transform retains S4 and S5 and reaches the S7 output framing gate with zero eligible bindings, builds or provider executions. [Cardinality review evidence and replay](evidence/v5-h5b/guided-sort-cardinality-resolve.json)

Two resolve-only lookups tie S7 to the exact raw `x09/write_lines` binding and detached writer contract on the original parent. The miner's readback reproduces and five direct and four historical ordinary successes match the LF byte rule. Zero records produce zero bytes and one empty record produces a single LF. The resolver refuses a same-header sorter and a repinned witness missing its final LF. Omitting S7 reproduces the preceding lookup, including S4, S5 and both cardinalities. The current catalog has zero qualified rows for the exact writer, so writer admission remains open. The trial records zero eligible bindings, application builds, qualifications or provider executions. [Writer review evidence and replay](evidence/v5-h5b/guided-sort-writer-resolve.json)

The isolated Qt window now opens the saved sort failure and shows both the original permutation-evidence diagnostic and the later missing qualified writer finding, with the S7 source quote. Two matching widget replays preserve the original job and approval bytes, and the draft and scripted re-export match the archived inputs. A stale draft, crossed job or generation, and stale or crossed lookup all refuse. The normal entry without a review profile leaves the action hidden. The readback launches only the widget and writer admission remains open. [Saved failure review, launcher and replay](evidence/v5-h5b/guided-sort-writer-diagnostic.json)

### H5b Expert clause approval

The isolated shared draft reviewer identifies all six uncovered clauses in the unchanged coarse Expert import and blocks approval, export and build. The Qt reviewer retains the proposed file values, opens the clauses independently, and records one explicit strict-domain answer and six confirmations. The resulting export reaches 9/9 intent fields and 13/13 behavior cases on the same catalog and program digest as the parent.

A separate Expert request with an unspecified input domain still approves. Both LF modes retain 10/10 behavior checks, and Guided JSON retains 13/13. Editing the Guided output unit reopens review and invalidates the old approval. Removing the repaired domain value while keeping its reviewed links also refuses. Two complete scorecards matched byte for byte and all six protected Qt suites passed. Clause coverage validates the citations and linked fields. The scripted reviewer supplied the semantic decisions. [Patch, receipts and replay](evidence/v5-h5b/expert-clause-approval.json)

### H5b native file-request clarification

The native clarification CLI accepts an explicit file-request mode. It preserves the entire request through cited review, including the JSON input's final LF, and offers the registered input-format question with the original clauses. The repeated replay submitted ten field answers, three clause confirmations and one approval for LF, and nine field answers, six clause confirmations and one approval for JSON. The caller selected the citations and supplied the answers. The ordinary CLI consumed the frozen goals and passed all 10 LF and 13 JSON checks with the same goals and binary hashes as Guided.

Quick asked zero questions and stopped before catalog access on both requests. The targeted path kept skipped and unconfirmed requirements open. Stale and crossed-byte tickets, invalid answers and premature approvals refused; decline emitted no frozen goal. The calculator question and six protected Qt suites passed. Both scorecards matched outside scripted wall time. The opt-in trial measures a native handoff with explicit review and leaves the default intake scope open. [Inputs, answers, controls and replay](evidence/v5-h5b/native-file-clarification.json)

### H5b S3 reviewer-effort runner

On pinned `c1177fa`, the targeted and Guided arms retained the same substantive review actions under a shared policy. LF required 10 request-derived answers, 13 citation choices, three clause confirmations and one approval per arm. JSON required nine request-derived answers, 15 citation choices, six clause confirmations and one approval per arm. Guided made one extra category choice for JSON and used the Qt export action; it also attempted catalog browsing for LF. Both arms preserved the corresponding goals and executable hashes and passed 10/10 LF and 13/13 JSON checks.

An authored undecided output-format case recorded one skip per arm, with approval blocked and zero behavior cases run. A paired supplied decision recorded one new answer in each arm and left the other obligations open. Two reference and control replays agreed outside scripted timing. A separately pinned JSON byte-oracle transport control passed 3/3 per arm. The runner takes a fixture by argument, and the independent public cohort awaits its frozen handoff. [Evidence, fixture format and replay](evidence/v5-h5b/reviewer-effort.json)

### H5b S3 independently frozen public replay

The two replays reused pinned `c1177fa` in both arms. The independently authored shipment task required nine answers already present in the request, one new LF-framing answer and three clause confirmations per arm. Intent matched 10/10, and all eight fresh LF cases passed. JSON required nine request-derived answers and five clause confirmations. The strict signed-64-bit domain came from the request. Intent matched 9/9 and all 13 pinned behavior cases passed. The independent extra input returned `[7]` in both arms and is scored separately.

The badge-log task recorded nine request-derived answers, two confirmations and one skip. The separator question and its source stayed open, so approval, build and behavior execution were zero in both arms. The adapter schedules the ready reviews before the final skip because the native ticket and Qt UI keep the skipped question active. The shared draft check reproduced the original order, with Guided matching after sorting the field links it emits in display order. Both non-timing scorecards and the supplemental receipts reproduced. [Seals, adapter and replay](evidence/v5-h5b/frozen-reviewer-effort.json)

### H5b cited file-format proposals

The opt-in native and Guided front ends share one proposer for input and output MIME fields. It joins direction-scoped format phrases to exact request bytes and available question options. Reviewers can select the proposed group, change a value or leave it open. Clause confirmation and approval are separate. The two format restatements were replaced by reviewed proposals on every task. Scripted operations fell by three in native and seven in Guided per task, including the proposal dialog operations. Clause confirmations and the manually answered LF-framing question were preserved.

LF passed 10/10 intent fields and 8/8 behavior checks. JSON passed 9/9 and 13/13, plus the separate `[7]` witness. The separator still stayed open after Skip. Both conflict and mixed-direction controls withheld the uncertain proposals. A reviewer corrected one format and rejected the other in both arms. Unregistered values and premature approval were refused. Two repeated scorecards agreed and no wrong approvals were observed. [Patch, action counts and replay](evidence/v5-h5b/cited-format-proposals.json)

### H5b fresh format-proposal precision

On 12 independently authored requests in six contrast pairs, native and Guided reproduced the same initial offers and open drafts across two runs of `7b8a391`. Input precision was 3/3 and recall was 3/9. Output precision was 2/2 and recall was 2/9. Each direction had zero wrong values and zero offers on the three unspecified fields. The scorer verified five literal spans in the correct Read and Write clauses. The proposer missed noun-led and reverse-order phrasing, Return and Keep, and explicit values beside a literal JSON mention. The cases with a ruled-out JSON format produced no incorrect offer.

The request and existing registry were the only product inputs. Viewing and cancelling the proposal dialog preserved the draft. Both fields remained unset, all source clauses remained unresolved and approval stayed blocked for every case. [Evidence, pair audit and replay](evidence/v5-h5b/fresh-format-precision.json)

### H5b same-session Quick to Guided handoff

The isolated Qt creation flow runs the ordinary native Quick attempt and offers Guided after an incomplete result. All six attempts across two replays reached the ACE enumeration limit before catalog access and emitted no program or typed facts. Continue preserved the request bytes and cited clauses. The existing proposer offered two cited formats, and the scripted reviewer applied them, answered seven remaining questions, confirmed five clauses and explicitly approved the JSON build.

The approved goal matched 9/9 intent fields and the emitted executable passed 13/13 behavior checks in both replays. The badge-log Skip left the separator and its source clause open. Decline preserved the initial draft. Both controls recorded zero approvals and build attempts. The two scorecards match, all six protected suites passed, and the published revision offered a voluntary retest. [Receipts, scope and replay](evidence/v5-h5b/quick-guided-handoff.json)

When the pinned Quick runner records exit 124, the same window retains the deadline diagnostic and offers an explicit choice to continue. Two scoped CPU-pressure runs reached the original 30-second deadline on the frozen workshop request. Continue opened all 19 clauses in a fresh unapproved draft, including when the test supplied malformed partial CLI output. Each reviewer completed 21 scripted answers, 19 confirmations and one approval with zero request re-entry. Both programs passed the 30 public checks. Decline and the crossed receipt and request controls started zero Guided builds. The archived Quick sum profile still delivered a verified program that printed `15`. [Timeout receipts, controls and replay](evidence/v5-h5b/quick-timeout-handoff.json)

### H5b independent Quick outcome routing

On the sealed candidate, Quick returned `resource_limit` and `unsupported` on separate replays of the new LF request. Both parser diagnostics preceded catalog access and both offered Continue and Decline. The scripted reviewer continued with zero request re-entry, answered ten fields, confirmed the three carried clauses and approved one build per replay. Guided matched 10/10 intent fields and passed 8/8 behavior cases each time.

The numeric Quick control failed at the sanitized link under the 1 MiB launch allowance. At the documented 8 MiB launch allowance, it passed 74 native checks. Its actual executable returned `3` for lines `5`, `5` and `-2` under the 1 MiB behavior allowance. The failed link and successful Quick result both kept the Guided offer hidden with zero Guided builds. The raw scorecards retain the LF status difference, and the routing verdicts match exactly. [Frozen inputs, receipts and replay](evidence/v5-h5b/quick-outcome-routing.json)

### H5b Quick compile and execution limits

The isolated native stream profile uses 8 MiB for compile and link, and the target runner applies 1 MiB to execution. The numeric Quick result reported 74 checks and its executable returned `3` through the same target runner. The trace showed two validation jobs and 148 successful kernel limit settings at 1 MiB. Regular and sanitized write probes accepted the boundary byte and refused the next. A widened probe detected the extra byte.

The 1 MiB build control showed the link stage and file limit in Qt, preserved the draft and started zero Guided builds. The LF request still entered Guided with zero re-entry, and passed 8/8 after explicit approval. Two scorecards matched, and all eight protected native and Qt suites passed with private test state. [Limits, routing receipts and replay](evidence/v5-h5b/quick-phase-limits.json)

### H5b one native validation job per Quick request

The phase-aware dispatch called the stream builder and then reached the ordinary stream branch in the same native request. Both jobs compiled and checked the identical specification. The second job replaced the first in the result returned to Qt. The fixed dispatch returns the result from one job.

In two matched local pairs, numeric Quick fell from two jobs and 148 target launches to one job and 74 launches, evenly split between regular and sanitized targets. Qt wall times were 10.929 s to 5.586 s and 10.870 s to 5.537 s. Both executables matched byte for byte and the candidate returned `3`. The forced link failure still named the stage and limit, with zero target launches and zero Guided builds. LF retained 8/8 behavior and zero re-entry. Both routing verdicts matched, and all eight protected suites passed. [Caller trace, timing receipts and replay](evidence/v5-h5b/quick-single-job.json)

### H5b Quick post-delivery review

Successful native Quick publishes the verified executable to H3a and offers Try this version in the creation window. The archived sum request produces stdout `15` for the frozen stdin, and the count control still produces `3`. Each result uses one native job and 74 validation launches. The trial pins the same executable digest as native validation and revision publication. The satisfaction prompt appears after the trial.

Scripted No stages a change tied to the tried revision and input. Dismissal leaves the trial available without an acceptance record. Both reopen controls restore the exact version and trial, and the No control restores its feedback. The forced link failure offers no review. Both scorecards matched, all eight protected suites passed, and the archived file delivery republished and passed its scripted review control. Tester acceptance remains open. [Evidence, replay and tester launch](evidence/v5-h5b/quick-post-delivery.json)

### H5b Quick stream revision and retest

The scripted reviewer opens the archived sum project’s saved change and confirms one stdout line with the sum followed by the count. The native builder validates the typed edit in one job with 74 regular and sanitized checks. The saved input returns `15` on the retained parent and `15 4` on the child, so only the child satisfies the revised check. Twelve paired checks cover original sum, input and error behavior across stdin and the optional file argument.

Cancel leaves the copied parent project byte-identical and starts zero jobs. Confirm retains both exact versions. Reopening the child starts with a blank trial and offers the satisfaction prompt after running it. Two scorecards matched, all eight protected suites passed and the file-goal review control passed. This evidence records scripted actions and leaves tester acceptance open. [Evidence, replay and Qt launch](evidence/v5-h5b/quick-stream-revision.json)

### H5b Quick feedback follow-up

In a copy of the archived Quick sum project, the scripted tester tried the program, chose No and asked to keep a single sum with two decimal places. The parent profile proposed sum then count on one line. The baseline offered Confirm and build and Cancel. The revised dialog adds Keep unresolved, which records a follow-up against the existing request, trial and version.

Reopening showed the exact wording and retained trial output, kept the parent current and removed the unresolved report from the build choices. The separate supported request remained selectable. The unresolved path started zero builds, and a direct worker control refused before creating build outputs. The supported sum-plus-count replay still returned `15 4`, passed 74 validation launches and all 12 paired preservation checks, and reopened for retest. Two scripted scorecards matched. Personal acceptance remains open. [Evidence and replay](evidence/v5-h5b/quick-feedback-follow-up.json)

### H5b Quick fixed-decimal revision

The isolated Qt review reopens the exact saved two-decimal report and keeps its original trial and parent. The reviewer selects the decimal places and previews a single sum before confirming. Cancel and Keep unresolved start zero builds. The worker also refuses an unsupported precision and an edit missing the exact follow-up link before reaching the native builder.

The normal native builder verified the confirmed change with 74 regular and sanitized launches. The saved input produced `15` on the parent and `15.00` on the child. Both stdin and the file argument passed nine paired checks, including negative and zero totals, rounding and input errors. The sum-plus-count control retained its executable digest and output. Both scripted scorecards matched, and the child reopens with its own trial and a satisfaction prompt. The launcher opens a separate tester copy. Personal acceptance remains open. [Evidence, replay and retest](evidence/v5-h5b/quick-decimal-revision.json)

### H5b second No and retest

The isolated tester launcher starts with the verified two-place sum and supplies the pinned revision profile on launch and resume. A scripted tester tries `15.00`, chooses No, and saves a request for three places. The request and trial reopen. Cancel leaves the parent current with zero jobs. Explicit confirmation in a new session builds the third version through the ordinary native worker.

The immediate parent fails the new check, and the child returns `15.000`. All three versions and their report and trial links remain available. The child passes 74 native validation runs and 18 paired stdin and file checks. It shows a fresh satisfaction prompt after a new trial. Two non-timing receipts match. Protected stream, Qt, sum-plus-count and file review behavior passed. The choices were scripted, and personal acceptance remains open. [Evidence, replay and tester handoff](evidence/v5-h5b/quick-second-no.json)

### H5b Guided to Expert mode check

Two scripted replays of Groundwork's frozen shipment-log fixture reached identical partial drafts in the ordinary Qt window. Eight cited answers and the confirmed output clause were saved. Framing and two source clauses remained open, so the shared validator and window blocked approval, export and build. The switch arm stopped at the missing Expert action. The typed-draft import entry opens a document, and the window offers no Expert view of the active draft.

The staying-in-Guided control used two more answers, two source confirmations and explicit approval with zero request re-entry. Its exact export matched 10/10 intent checks. The isolated native CLI selected read_lines, byte_lengths and write_numbers and the emitted program passed the eight frozen behavior cases in both runs. The repeated scorecards match. [Evidence and replay](evidence/v5-h5b/expert-mode-switch.json)

### H5b Guided and Expert draft continuity

The isolated Qt window now switches between Guided and Expert on the active draft. Expert shows the typed goal and applies field values through the same cited controls. Switching to Expert and back with eight submitted answers preserved the original request, decisions, citations and open framing question. Approval, export and build stayed blocked. The scripted Expert edit applied the frozen LF framing value. It retained the source citation on returning to Guided and produced the same partial draft as answering in Guided. The remaining separator and source review still blocked approval.

Both arms finished the remaining review and explicitly approved the same export. The exact exports and emitted programs matched byte for byte, with 10/10 intent checks and 8/8 behavior cases per arm. Two non-timing scorecards matched. This is a scripted development result on one task. [Evidence and replay](evidence/v5-h5b/expert-mode-replay.json)

### H5b Expert formal editing and reapproval

Expert can now edit the active versioned file goal as JSON. The isolated editor applies one previously answered field through the shared registry and draft validator. On the frozen JSON count task, the scripted reviewer changed the confirmed output unit to bytes in Expert and restored unitless in Guided. Only the linked output clause reopened. Both modes blocked export and build until the reviewer reconfirmed the clause and explicitly approved the new review. The original approval pin was invalid after reconfirmation.

Invalid JSON, an unregistered option and a direct edit to admission metadata preserved the saved draft byte for byte. The reapproved goal and emitted executable matched the archived Guided control, with 9/9 intent checks and 13/13 behavior cases on each replay. [Evidence and replay](evidence/v5-h5b/expert-formal-edit.json)

### H5b formal editing of an imported Expert field

The ordinary Qt import contains a unitless output with a mapped R1 citation and no registered answer origin. The previous editor refused the change. The new Expert action lets the reviewer confirm the existing field and displayed R1 source before editing. An omitted or cancelled link preserves the saved draft and its approval.

Changing the unit to byte in Expert and restoring unitless in Guided opened R1 and disabled both delivery actions in each mode. The reviewer reconfirmed the original file facts and explicitly approved the revised draft. The stale approval was refused. The restored export preserved the original request and source facts, with the input domain still unspecified and a new admission record for the linked field. Its file semantics, executable and 13 behavior verdicts matched the archived optional-domain control twice. [Evidence and replay](evidence/v5-h5b/expert-imported-field.json)

### H5b imported format source audit

The frozen aligned import offered input format from R1 and output format from R2. Both scripted confirmations reached export after fresh approval. Cancelling preserved the saved draft and approval. The crossed choices were absent and both exact requests were refused by the shared link validator.

Swapping the two imported format mappings left the initial draft eligible for approval. The dialog offered both crossed links with the verbatim quotes, and scripted confirmation and fresh approval exported both. The corresponding aligned and swapped exports matched byte for byte. The shared validation checks whether the cited imported mapping binds the field and value. Judging whether the quote supports the input or output direction remained with the reviewer. Two scorecards matched and no app build ran. [Evidence and replay](evidence/v5-h5b/expert-import-source-audit.json)

### H5b explicit format direction validation

The isolated shared validator blocks the two explicit direction contradictions on the frozen swapped import. Qt disables approval, export and build. The backend refuses both imported links and both wrong source corrections. A scripted reviewer corrects the two mappings through source review, preserving the original citations and unrelated bindings. The intermediate draft still blocks approval, and the corrected draft requires a fresh approval. Its link exports match the aligned controls byte for byte.

Both aligned exports match the prior audit. The mixed-direction clause still accepts explicit review of both formats. The optional-domain import with no recognized cue remains approval-ready and exports both format links. Two scorecards matched, all eight protected suites passed, and the replay started zero app builds. [Evidence and replay](evidence/v5-h5b/expert-import-direction.json)

### H5b independent paraphrase audit of format directions

On ten frozen imports, the candidate detected one of eight wrong format citations, compared with zero on its parent. It detected one of four output-field conflicts and zero of four input-field conflicts. Draft 08 lost both linked exports and its initial export because the validator detected its output-field conflict. Its input-field conflict remained undetected. The other three conflicting drafts still exported and each had two wrong links reach export.

All twelve valid citations exported in both arms, including all four links on the two mixed drafts. The matched replay twice recorded the draft verdicts, the two direction decisions per draft, the actual export bytes and the verbatim missed quotes. Confirmations were scripted. [Evidence and replay](evidence/v5-h5b/expert-import-paraphrases.json)

### H5b bounded offline format roles

An isolated opt-in fallback joins an exact JSON array span to its governing ACE/ERG action and argument or preposition. It requires agreement across complete readings. Two new input-role proofs, for numbers arriving in a JSON array and a JSON array supplied to a counter, identify crossed output citations. The named-file controls abstain. The crossed draft with the filenames still exports after its readings hit the ceiling. The other three crossed drafts stop after one of their two conflicts is detected.

On the same ten development drafts, detected conflicts increased from 1/8 to 3/8 and wrong links reaching export fell from six to two. All twelve valid format citations and both mixed drafts stayed reviewable. Median cold native review rose from 52 ms to 1.13 s and p95 from 53 ms to 4.65 s, including the sandbox launch. This comparison measures scripted import and export. [Evidence and replay](evidence/v5-h5b/expert-import-ace-roles.json)

### H5b ACE review across successive imports

The old eight-entry cache skipped review of new quotations once full. Opening the crossed “arrives in a JSON array” import first blocked approval in Qt. Opening it after eight distinct quotations left it approval-ready and a scripted approval exported it. The isolated least-recently-used cache retains eight entries and reviews each miss. In both import orders the repaired window blocked that draft and matched every fresh review on field blockers, source-link choices, approval and export. Both orders detect 3/8 crossed citations, stop 3/4 conflicting drafts and retain both mixed drafts for review. One conflicting draft still exports.

Two replays produced byte-identical scorecards. The delayed import went from zero ACE launches to two. All 24 repaired cached edits launched zero parses and reached a visible update at p95 7.845 ms against the provisional 200 ms target. Reopening cached drafts reached p95 4.785 ms over 42 samples. Cold first imports reached p95 4.480 s over 20 samples. The timings cover scripted Qt actions through event processing with exec-only tracing. ACE remains opt-in. [Evidence and replay](evidence/v5-h5b/expert-import-ace-cache.json)

### H5b cancellable background format review

The isolated Qt path shows the imported request and its requirements during ACE review. The review worker handles one import at a time. Cancel stops the active parser and offers retry. Opening another draft cancels the old worker, and the completion handler applies only the current import's result. Both scripted interruption trials reaped the live parser, blocked approval and delivery during review, and exported the replacement draft only after its own completed review and explicit approval.

Two matched replays gave identical scorecards. On each of the ten imports, displayed blockers, approval eligibility, offered source links and exact exports matched the synchronous reference. Each cold arm launched ACE 15 times per replay. First responsive view reached p95 14.614 ms, down from 4.548 s. The background verdict still took 3.932 s p95 over 20 imports. Cached edits reached p95 7.680 ms with zero parser launches over 24 samples. Cached reopen p95 rose from 5.635 to 19.820 ms. The two cancellations showed their status within 0.368 ms and observed the child reaped within a further 29.327 ms. The timings cover traced Qt actions and the choices were scripted. The existing review still misses one conflicting draft. [Evidence and replay](evidence/v5-h5b/expert-import-ace-background.json)

### H5b fresh import role comparison

On ten evaluator-frozen public imports, enabling ACE changed no completed Qt observation. Both arms detected the same 1/8 wrong citations, stopped 1/4 conflicting drafts and exported six wrong source links. All 12 valid links exported and both mixed drafts remained reviewable. The four named-file drafts contributed four wrong links. Neither arm detected any of them and all four reached export. The one detected citation linked “Read the JSON array of whole numbers” to the output format in draft 05. The receipt records all six exported wrong links with their exact quoted sources and export digests.

Both non-timing repeats matched. First responsive view stayed near 16 ms p95. Final decision took 16.745 ms p95 with ACE off and 3.845 s with it on, over 20 fresh views per arm. ACE launched 15 times per replay when enabled. The measured cohort supports keeping ACE isolated and parking its use for approval. [Evidence and replay](evidence/v5-h5b/expert-import-fresh-ace.json)

### H5b explicit format source review

The isolated Qt approval view now offers a review dialog for unique direct imported format citations. It shows input and output formats with their exact quoted clauses and lets the reviewer reassign either link. On the same six scripted choices, the existing view had no correction path for the two unflagged crossed named-file drafts. The revised view saved all four corrected links, preserving the goal, original clauses and other facts. Each correction took four actions plus explicit reapproval. The old approval pin failed after each edit, and cancellation preserved the draft and approval in all six revised trials. Both aligned and both mixed drafts retained their existing sources.

Automatic scoring across the ten frozen imports was identical in both arms with ACE off. It detected 1/8 wrong citations and six wrong links reached export. Two deliberate single-field reversals also exported after fresh approval, one per direction. The new control gives a reviewer a way to correct mappings while ambiguity still requires judgment. Both non-timing scorecards matched. [Evidence and replay](evidence/v5-h5b/expert-import-format-source-review.json)

### H5b format-source keyboard review

The baseline opened the optional review from keyboard focus. The focused selectors exposed the short source IDs and empty Qt accessibility descriptions. Escape closed the dialog and left the parent without keyboard focus. Restoring focus in the review dialog exposed a second focus loss in the JSON picker during the keyboard save.

The isolated repair exposes the selected role and exact quote through each focused selector's accessible description and restores focus after the dialogs close. Two matching keyboard-only runs checked both roles before and after changing each source at 360 and 760 pixels. All eight checks per run exposed the full quotation and its visible label. Escape kept the approved draft intact. Apply saved input R1 and output R2, disabled export until explicit reapproval, and then exported the expected goal. ACE stayed off. [Evidence and replay](evidence/v5-h5b/expert-import-format-keyboard.json)

### H5b first-pass tester launcher

The local launcher pairs the frozen forms with Qt revisions `1a35c5f` and `bf04d73` in four counterbalanced sequences. Each pseudonymous token gets one block of each form. The same recorder accompanies both real review windows. It supplies neutral instructions, keeps source review optional, records the first judgment and intended citations, and captures actual saved drafts and exports with action and active-time records. Pause retains the case and any saved changes. Skip ends the case separately.

Two simulated development replays matched. They preserved a first judgment and intended citations through resume, distinguished a pause before judgment from a skip, and captured the baseline and accessible drafts and exports. The pinned Qt products initialized the local display without enrolling a tester. The human results directory is empty at handoff. [Launch and evidence](evidence/v5-h5b/reviewer-first-pass-launcher.json)

### H5b first-judgment display capture

The updated launcher records the exact format mappings and Qt requirements text shown at the first Keep, Change or Unsure. It records applied changes to the displayed mappings separately from opening a review, changing a provisional selection or cancelling. A resumed view retains the edit history even when an unsaved edit gives way to the reopened original. Scoring can distinguish original, post-edit and unverified judgments.

Two matching simulated replays inspected source alternatives, cancelled and recorded an original judgment with zero applied edits. A separate case applied an unsaved correction, paused, reopened the original and reapplied before Keep. The recorder retained both applied changes and captured input R1 and output R2 before any save, with Keep classified as post-edit. Both pinned builds and the frozen human assignment remain in use. Human results remain empty. [Updated launch and evidence](evidence/v5-h5b/reviewer-first-judgment-display.json)
