# C++ source transition

The November runtime migration covered the installed product. Experimental runners, benchmarks, test drivers and archived implementations still contained first-party Python. The source-language requirement now applies to both checkouts. Both checkouts now enforce the source-language gate. The miner resumed Track A after both scans passed.

The pre-conversion Git checkpoint is `22ea5a8f49b156ceb63847afe7265d070e94b5aa`. The full verified Git bundle, the uncommitted H0 script, baseline hashes, comparison inputs and test receipts are in `$CORPUS_ROOT/experiments/cpp-source-transition-7wNcuKt1`. Historical protocols can be reproduced in a separate checkout at their recorded revision. Retired code stays accessible through Git history. Existing corpus generations and experiment receipts retain their original hashes.

## Verified replacements

| C++ entry point | Verification |
|---|---|
| Symbolic worker, maintenance tools and public CLI | 40 native tests passed. The separate core configuration passed all five tests. The isolated installed-runtime test covered fact lookup, generated target emission, C++ compilation, runtime traces, legacy search and shadow mode. The staged prefix passed the source-language check. |
| `brick-index-formats` and `brick-register` | Indexed provider data agreed with the 105-provider reference. The 25- and 50-addition registrations agreed on JSON content and header bytes. The private learning fixture agreed with its historical counterpart. |
| `brick-operation-check` | Tested 50 operations on release-101 and 52 on the XML/XXH32 staged bundle. Each test used actual planner-emitted C++. Two private mutants failed on hash truncation and XML data loss respectively. |
| `brick-learning-check` | Replayed admission and transfer. The five-check scores were 2 before learning, 5 with the learned adapter and 2 after removal. A deliberately failing independent client prevented publication. |
| `brick-end-user-check`, `brick-hard-benchmark` | Native SQLite queries reproduced all 500 frozen expected outputs. Native checks matched all 500 original verdicts across the 86 retained programs and a negative control for each of 14 missing programs. The report reproduced the original 100-row TSV byte for byte and its detailed JSON semantically. Independent replay found the original 52 programs passing all five checks. The archived suite recorded 39 verified deliveries. |
| `brick-report-check`, `brick-row-replay`, `brick-grounding-oracle` | Converted independent report checks, supplied-plan replay and provider-planning controls. The six report receipts matched the originals. The miner also reproduced its 100-request supplied-plan comparison with these consumer tools. |
| `brick-converter-check` | Exercised five archived JPG/PDF candidate executables with Qt image decoding, Poppler rendering and sandboxed execution. The verified PDF converter passed five checks and the known partial PDF converters passed two each. |
| `brick-train` and `brick-quota-transport` | The two native fits matched the archived validation scores (17/17 and 14/17). On the 50-card fit, all 236 labeled feature rows matched and all 53 downstream role assignments agreed. One training-row decision changed from a false award to correct abstention. The fitting algorithm changed from scikit-learn L-BFGS to OpenCV conjugate gradient on the same regularized objective. Persisted models remain pinned. A seeded cooldown followed the skip and recovery paths without a network call. |
| `v5-baseline` | The no-network rerun reproduced every non-timing field of the H0 reference, including both 108-query ranking digests, SQLite outcomes and Soufflé closure. |
| Optional generated Python targets | The C++ emitter writes target sources only when this language is requested. The Qt verification harness is C++ and runs inside the selected target interpreter. The pinned ANTLR grammar produces parser resources at build time. The installed CLI emits a target without invoking Java or Python. |

## Completion and scope

The main checkout started with 253 tracked Python paths and one uncommitted H0 driver. The runtime migration had covered the installed engine while leaving research drivers, generated examples and development tools in the checkout. Main and miner now each scan clean for Python source, bytecode, interpreter entry points and embedded shell helpers. The physical scan includes ignored files and prepared SDKs. Native CTest registers separate tracked/pending and physical checkout gates when run in a Git checkout. The miner checkpoint is `40c0993`.

Current code and retained artifacts have different dispositions.

- The default generated language is C++. An explicit Python target remains available and generates outside the checkout. The native worker refused both a direct in-checkout output directory and a symlink resolving into it before writing anything. The on-disk C++ host, renderer and verifiers need no Python interpreter. Running a requested PySide target needs its own target environment.
- The hard benchmark, transfer evaluator, grounded replay, catalog registration, training and release checks have native entry points. The cross-domain oracle reproduced all 27 fixture verdicts and the file-processing oracle reproduced all 25. The three transfer programs matched all 15 check results. A grounded H054 resume reproduced the historical decision and all 13 call records without resubmitting. A change to its mode was refused.
- The optional decoder has a C++ test driver and 24 frozen fixtures checked with Ajv. On the existing 24 reranker pairs, the native importer and CPU reranker reproduced every reference token sequence and every score within 0.05. The largest observed difference was 0.0104. On 270 real BGE embeddings the native pack builder produced two byte-identical empty indexes. A 12-passage shard then passed encode, patch, audit and search. This pilot does not measure full-corpus training quality.
- Retired one-off scripts remain executable from the pre-conversion revision in a separate research checkout. These include the old QA scoring and ablations, chat-corpus phrase mining, experimental reader fine-tuning, the FAISS-specific fit/export and parked interpreter studies. Their frozen protocols, metrics, inputs and source hashes are preserved. Their obsolete training interfaces have no current C++ equivalent. The native TSV evaluator, pack tools, algorithm tests and public application paths remain in the working tree.
- The C++ ranker implements the deployed search ABI. The Java SEMPRE probes and original Rust/Tantivy indexer sources are likewise archived at the pinned Git revision. H0/H1 can still call the real compiled Tantivy reference through its C ABI. Build metadata, shell launchers and declarative jq, Soufflé and Prolog rules remain. [Local reference setup](local-setup.md#pinned-tantivy-comparator-for-research)

Run the three language checks below. The first two cover the checkout. The third checks a staged installation.

```sh
build/native/unllm-language-check source "$PWD"
build/native/unllm-language-check physical "$PWD"
build/native/unllm-language-check install /path/to/prefix
```

The USB transition directory contains `before.bundle` (SHA-256 `e68a3ad62ddd23cc2a4498e4403bd533b88c8f5da8a84725ae1b56ca9a463330`), the original uncommitted baseline, `source-disposition.tsv` with all 253 original blob IDs, and the per-test logs. Ignored files were compared before removal from the checkout. Bulky local environments were moved intact to the external user-state path recorded in `local-history-root`. Historical outputs on the corpus drive were left in place.

The final main suite passed 42/42, including both language gates. The miner independently replayed its 100-request baseline and all 500 staged checks at `40c0993`. The clean build initially exposed three test failures caused by a missing `jq` in the build sandbox. After restoring the native test tools to its allowlist, all 40 isolated checks passed. The execution trace recorded zero Python, Cargo or rustc invocations. Independent checks also covered the installed prefix and the conditional target-language path. [V5 reconciliation and subsequent work](V5_RECONCILIATION.md)
