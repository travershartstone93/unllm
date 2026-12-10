# unllm

UNLLM answers questions from local knowledge and builds C++ programs for supported requests. The V5 native builder reviews requirements, selects qualified catalog bindings, and emits a program or reports the remaining gap. [V5 plan](docs/UNLLM_MASTER_PLAN_V5.md) · [Implementation and evidence](docs/V5_RECONCILIATION.md)

| Component | What it does | Needs | Status and evidence |
|---|---|---|---|
| [Core library](docs/core-library.md) | Reads questions about a known domain, identifies times, topics and entities, and turns facts into English answers. No model inference at runtime. | C++20, SQLite with FTS5, threads | Powers Ask in ActivityScope. Passed 111/111 project-authored exam questions. On 159 project-curated phrasings, the analyzer marked 75% understood, matched 16% to banter and classified 2% as poor refusals. [Exam and coverage protocol](docs/core-library.md#evaluation) |
| [Reference packs](docs/PACKS.md) | Searches local texts by words and embeddings, reranks passages, then quotes one or uses a local model to write a cited answer. | Downloaded packs and indexes, SQLite, ONNX Runtime and SentencePiece for reranking, optional Ollama reader | On 50 Haiku-authored, Opus-reviewed questions selected because Qwen missed them from memory, the resident pipeline matched 37 answer keys. The earlier rules matched 6. [Protocol and scores](docs/PACKS.md#reference-pack-evaluation) |
| [Symbolic engine](docs/UPGRADE.md) | Answers from asserted facts and constructs utilities and stateful programs from supported behavior contracts. | Native Linux build, ACE/ERG, SWI-Prolog, Soufflé and cvc5. GUI targets also need Qt. | Research runtime with [validated examples](examples/upgrade/README.md). |
| [Algorithm synthesis](experiments/algorithm_ir/SYNTHESIS.md) | Searches a bounded set of program operations against typed examples and emits C++ and Python. | Native C++ build (includes cvc5), C++ compiler, Python to run Python output. | Passed reserved cases on 10/12 tasks designed by the implementing assistant. Development validation. [Protocol and task families](experiments/algorithm_ir/SYNTHESIS.md#frozen-development-evaluation) |
| [V5 native builder](#build-and-test-v5) | Reviews supported English requests or approved specifications, selects qualified providers and builds C++ file tools. | Native Linux build, reviewed catalog and file-build profile | The LF record-digest and ZIP index workflows passed on the live catalog with model calls disabled. The Qt specification builder supports typed draft editing, review and export. |
| [Hosted C++ coding pilot](experiments/boilerplate/integrated/README.md) | Uses a hosted interpreter with local component selection, assembly and optional hosted repair. | OpenCode, UDPipe, BGE, native tools, external brick corpus and a task evaluator | A direct-generation baseline exists for two converter requests. [Comparison](docs/EXPERIMENT_LOG.md#b17-direct-generation-of-the-two-converters) · [Pilot setup](docs/local-setup.md) |

## Quickstart for the core library

From the repository root on Linux, with CMake 3.20 or later, a C++20 compiler and SQLite development files installed, run the following commands.

```sh
cmake -S . -B build-core -DUNLLM_SYMBOLIC=OFF -DUNLLM_TANTIVY=OFF -DUNLLM_ONNX=OFF -DUNLLM_RERANKER=OFF
cmake --build build-core --target unllm_tests --parallel 4
ctest --test-dir build-core -R '^exam$' --output-on-failure
```

This builds the static library and runs its exam using data in the checkout. [C++ usage example](docs/core-library.md#using-the-analyzer)

## Build and test V5

Use the Linux native dependencies from the [installation guide](docs/UPGRADE.md#reproduce-installation-and-checks), including Qt 6 for the specification builder. The model-free examples and full H5b replay use the mounted research corpus. Point `CORPUS_ROOT` at its directory containing `boilerplate` and `experiments`. Run these commands from the repository root with Ninja and jq installed.

~~~sh
export CORPUS_ROOT=/run/media/whisper/UNLLM_CORPUS/unllm
mountpoint -q "$(dirname "$CORPUS_ROOT")"
run=$(mktemp -d "$CORPUS_ROOT/experiments/v5-unllm-XXXXXXXX")
mkdir -p "$run/tmp" "$run/session"
chmod 700 "$run/session"
export TMPDIR="$run/tmp" XDG_RUNTIME_DIR="$run/session"

cmake -S . -B "$run/build" -G Ninja \
  -DUNLLM_ONNX=OFF -DUNLLM_RERANKER=OFF -DUNLLM_V5_H5B_CORPUS="$CORPUS_ROOT"
cmake --build "$run/build" --parallel 4 --target \
  unllm_cli v5-semantic-build v5-file-request v5-spec-builder v5-goal-draft \
  v5-goal-citation-checks v5-h5b-replay-checks brick_row_semantics_tests \
  v5-spec-builder-tests v5-spec-builder-persistence-tests \
  v5-spec-builder-catalog-tests v5-spec-builder-keyboard-tests
QT_QPA_PLATFORM=offscreen UNLLM_MODEL=off UNLLM_NO_SERVER=1 \
  ctest --test-dir "$run/build/native" --output-on-failure \
    -R '^(v5_application_goal_citations|v5_h5b_public_replay|v5_spec_builder(_persistence|_catalog|_keyboard)?|brick_(provider_composition|row_semantics))$'
~~~

### Run an ordinary file build

This example submits the public LF record SHA-256 request to the normal CLI. Use the live catalog and its matching reviewed profile. The JSON receipt gives the generated executable and its input and output arguments. An approved typed goal can use the same CLI with `--spec GOAL.json`. [Catalog and profile setup](docs/local-setup.md#active-reviewed-catalog)

~~~sh
request="$CORPUS_ROOT/experiments/v5-product-digest-main-DSLagBgm/frozen/record-request.txt"
mkdir "$run/lf"
(
  cd "$run/lf" || exit
  UNLLM_MODEL=off UNLLM_NO_SERVER=1 "$run/build/unllm" --json --code cpp \
    -- "$(cat "$request")" > build.json || exit
  program=$(jq -er '.program' build.json) || exit
  printf 'abc\n' > input.txt
  "$program" input.txt output.json
  cat output.json
)
~~~

### Open a typed specification draft

The Qt builder recomputes questions and blockers when it opens a draft. Answer or revise a question in the editor, then explicitly approve the current review to export a goal. [Catalog browsing, saving and export](docs/V5_RECONCILIATION.md#h5b-qt-specification-builder)

~~~sh
"$run/build/native/v5-spec-builder" \
  experiments/boilerplate/stress/v5/goal_questions.json \
  tests/cpp_migration/fixtures/spec_builder/conditional.open.json
~~~

## V5 checkpoint

**December 10, 2026.** The integration source tree `03b135973d` passed eight focused CTests, all 43 frozen H5b CLI cases, and 29 guarded cases. Its ordinary model-free CLI passed 7/7 LF and 10/10 ZIP checks on live manifest `147f1c8f`. The separate editable Guided replay passed 146 checks on its pinned staged catalog. [Integration evidence and replay](docs/local-setup.md#v5-verification-receipts)

**Staged consumer replay, paused.** On catalog `68d8a2d1`, the consumer checked 125 of 208 frozen goals. It delivered 124 programs, verified 2,885 output rows and confirmed that removing the selected binding blocked each of those 124 builds. One goal had no qualified provider in the stage. The remaining 83 goals, the PostgreSQL point comparison and the 540 supplemental cases are pending. The consumer code is on `v5/bulk-consumer`. [Consumer revision](https://github.com/travershartstone93/unllm/commit/24c878dcffd26367064470e4946ae0c3c2c43786)

Brick Miner staged 203 new selectable bindings on top of 337 inherited bindings. The goal of **200 net-new, distinct usable capabilities in one automated run** remains open. Live uses `boilerplate/active` at `147f1c8f`. [Brick Miner checkpoint](https://github.com/travershartstone93/brick-miner/tree/checkpoint/v5-2026-12-10)

## Limits

Applications supply domain vocabularies and facts. The core can refuse questions outside that domain. Reference-pack answers depend on what the installed sources cover. Program construction covers bounded tasks, and a generated program is checked against the supplied tests. Unrestricted natural-language programming and arbitrary repository changes are outside the demonstrated scope. [V5 master plan](docs/UNLLM_MASTER_PLAN_V5.md) · [Experiment log](docs/EXPERIMENT_LOG.md) · [MIT license](LICENSE)
