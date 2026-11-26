# C++ source transition

The November runtime migration covered the installed product. Experimental runners, benchmarks, test drivers and archived implementations still contained first-party Python. The source-language requirement now applies to both checkouts. V5 feature development is paused during the conversion.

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

## Enforcement and remaining work

Run `build/native/unllm-language-check source "$PWD"` for tracked and pending source and `build/native/unllm-language-check install PREFIX` for a staged package. The scanner detected all three negative controls: a Python filename, an extensionless interpreter entry point and a shell script containing embedded Python. A scan of ignored SDKs, saved development artifacts and virtual environments is a separate physical inventory.

At the first checkpoint, the source scan still reports 123 Python files in the main checkout. Remaining work includes reconciling the retained benchmark launchers, protecting historical experiment replay, handling ignored machine-local artifacts, and passing the source gate in both repositories. The runtime test count above excludes the intentionally failing source gate. No V5 milestone advancement follows from those test passes.
