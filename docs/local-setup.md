# Running the C++ coding pilot on the research machine

The repository contains the runner, planner, picker source and test protocols. The full brick bundle, archived emitter, replay tools, language models and converter fixtures live outside Git. For supported model-free file builds or the Qt specification builder, follow the [V5 quickstart](../README.md#build-and-test-v5). A fresh clone can run the [core library quickstart](../README.md#quickstart-for-the-core-library). To run the hosted pilot on another machine, supply the external assets below and point the environment variables at their locations.

## Required assets

| Location on the research machine | Used for |
|---|---|
| `/run/media/whisper/UNLLM_CORPUS/unllm` | USB corpus root. The runner reads the active bundle and experiment archives from here. |
| `$CORPUS_ROOT/boilerplate/active` | Catalog selector for a legacy executable bundle or a reviewed package containing its executable bundle. |
| `$CORPUS_ROOT/experiments/boilerplate-B16` | Converter catalog, reviews, UDPipe annotator and terms, fixture files and independent evaluator. |
| `$CORPUS_ROOT/experiments/boilerplate-B19` | Base C++ bricks, library definitions, emitter and Clang fix-it executable. |
| `$CORPUS_ROOT/experiments/boilerplate-B27/replay-tools/brick-picker` | Native picker binary. It can also be built from the [picker source](../experiments/boilerplate/picker/README.md). |
| `$HOME/.local/share/unllm-models/bge-small-en-v1.5` | BGE encoder weights, tokenizer data and configuration for the picker. |
| `.state/n16-bridge-8zw8jB/tools/ewt.udpipe` under the checkout | English UDPipe model for annotating each output role. Set `UDPIPE_MODEL` to its actual path. |
| UDPipe development headers and library | The native planner can reuse the picker's English model for repeated ranking citations. Set `UDPIPE_ROOT` to the distribution with `src_lib_only/udpipe.h` and `src/libudpipe.a` before configuring CMake, or supply `UDPIPE_INCLUDE_DIR` and `UDPIPE_LIBRARY`. Set `UDPIPE_MODEL` at runtime and `-DUDPIPE_TEST_MODEL=/path/to/ewt.udpipe` to exercise these controls in CTest. Builds without the library still accept explicit occurrence numbers and word ranges. |

Use the [native build guide](UPGRADE.md#reproduce-installation-and-checks) to configure the symbolic build on Linux. The pilot also uses OpenCode for hosted interpretation and optional editing, curl for fallback providers, Bash, jq, the SQLite FTS5 CLI, pkg-config, Clang and a C++17 compiler. The BGE picker needs ONNX Runtime. The C++ converter verifier uses Bubblewrap, Poppler utilities and Qt image decoding. The JPG converter links Leptonica. The PDF text and picture converter uses Poppler C++/GLib, GDK, GdkPixbuf, GIO and Cairo.

## Run the JPG-to-PDF case

From the repository root with the corpus mounted and the native build configured, set these paths. A different mount point works with the same corpus layout.

```sh
export CORPUS_ROOT=/run/media/whisper/UNLLM_CORPUS/unllm
export PICKER="$CORPUS_ROOT/experiments/boilerplate-B27/replay-tools/brick-picker"
export UDPIPE_MODEL="$PWD/.state/n16-bridge-8zw8jB/tools/ewt.udpipe"
export BGE_DIR="$HOME/.local/share/unllm-models/bge-small-en-v1.5"
```

Check the required assets and build the native targets before making a hosted call.

```sh
(
  set -eu
  test -x "$PICKER"
  test -r "$UDPIPE_MODEL"
  test -r "$BGE_DIR/model.onnx"
  test -r "$CORPUS_ROOT/boilerplate/active/providers/contracts.json" ||
    test -r "$CORPUS_ROOT/boilerplate/active/bundle/providers/contracts.json"
  test -x "$CORPUS_ROOT/experiments/boilerplate-B16/replay-tools/brick-requirements"
  test -x "$PWD/build/native/brick-converter-check"
  test -x "$CORPUS_ROOT/experiments/boilerplate-B19/emit"
  test -x "$CORPUS_ROOT/experiments/boilerplate-B19/compiler-repair"
  cmake --build build --target brick-provider-plan brick-header-emit
  ctest --test-dir build -R '^brick_(provider|header)_composition$' --output-on-failure
)
```

The run directory must be new. This example creates a fresh parent directory, submits the English request to the configured interpreter and prints the pipeline result.

```sh
pilot="$PWD/experiments/boilerplate/integrated"
work=$(mktemp -d)
printf '%s\n' 'Convert this JPG into a PDF' > "$work/request.txt"
CHECK_CASE=A "$pilot/run.sh" "$work/request.txt" "$work/run" "$pilot/convert-check.sh"
cat "$work/run/result.json"
```

On acceptance, `$work/run/project/converter` takes an input JPG and a fresh destination PDF path. For PDF text and JPEG extraction, use that task’s English request and `CHECK_CASE=B`. The evaluator chooses the fixtures. `BRICK_EDITOR=off` measures assembly with editing disabled. [Runner stages and provider order](../experiments/boilerplate/integrated/README.md)

## Active reviewed catalog

On December 10, 2026, the research volume selected the reviewed regular package through `$CORPUS_ROOT/boilerplate/active`. Its manifest pin was `147f1c8f7c119efccdf3c72ffa53525358a251355ea4a5311bf0b7d1e15f6e1c`. Its executable bundle pin was `9a033b7fe42767a5c337d302499a604c8a687d8414918b6c46450c1ed2880ba4`. The matching file-build profile used in the LF and ZIP replay was `38ab38d5a102de24d818cb395264196563bbdc22ffce9277750d11c907ddf0fe`. Keep the selected bundle mounted when running generated programs. Repository maintenance callers set `CORPUS_ROOT` and `UNLLM_MAINTENANCE_CATALOG_SHA256` to the selected root and executable bundle pin. [Current replay](#v5-verification-receipts)

The earlier activation of `1822836c` and its rollback exercise remain available as a pinned historical pair. [H1b activation and rollback receipt](evidence/v5-harness/t8-h1b-live-activation.json)

The legacy ranking and eligibility bundle and the rollback target are at `experiments/brick-miner/shared-needs-ot7p54bf/run-1/decisions/bundle` under `CORPUS_ROOT`. Its `SHA256SUMS` file has SHA-256 `e4564e3079f0b32b3379a411b170ce9af61ec80ab7938b6a974e724abd538328`. Use `BRICK_COMPONENT_CATALOG` for a one-run bundle override. Historical release-101 remains at `experiments/boilerplate-B32-FObAiR/release-101`. [Runner setup](../experiments/boilerplate/integrated/README.md)

### Reviewed file-build profiles

Install a reviewed file-build profile under `boilerplate/file-build/<manifest-sha256>/profile.json` beside the normal active pointer. Its schema is `unllm.file-build-profile/1` and `catalog_sha256` must match the captured manifest. The profile pins the compiler, qualification parent, detached reader stage, tested LF framing claims, writer stage, and JSON writer runtime. An exact text-writer replay can establish the string overload of the retained serializer. The evidence paths are relative to the profile directory, and system tool and runtime paths use verified absolute paths.

The installed worker requires the existing bubblewrap sandbox, the pinned compiler with its development headers, pkg-config, Qt Core, json-c, and the selected components' declared build dependencies. A selected family can add dependencies such as libcrypto. The catalog stays read-only during construction. Keep the previous reviewed generation and its profile available when switching the pointer so rollback restores the earlier route.

### V5 verification receipts

The paths below are relative to `CORPUS_ROOT`. The mounted evidence retains the manifests, scoped inputs and replay instructions.

| Checkpoint | Receipt or replay |
|---|---|
| UNLLM staged resolution, including H5b, guarded endpoints and ordinary LF/ZIP builds | `experiments/v5-main-integration-quuH8l6S/REPLAY.md` and `experiments/v5-miner-autonomous-200-n9FiROMn/public/main-unllm-integration-checkpoint.json` |
| Independent live LF and ZIP replay | `experiments/v5-evaluator-unllm-merge-wRgg9ZDG/ordinary/receipt.json` |
| Gnumeric/jq stage and independent acceptance readback | `experiments/v5-miner-autonomous-200-n9FiROMn/public/miner-corpus-scored-return.json` and `experiments/v5-miner-autonomous-200-n9FiROMn/public/main-mixed-stage-return.json` |
| SQL enrollment and the single-run target | `experiments/v5-miner-autonomous-200-n9FiROMn/public/miner-sql-enrollment-return.json` |

## Pilot evidence on disk

The [experiment log](EXPERIMENT_LOG.md) records results in Git. Some entries also link to raw artifacts kept on the research volume. Resolve the following paths relative to `CORPUS_ROOT`.

| Artifacts | Location |
|---|---|
| Focused converter repairs, deterministic assembly, combined picker runs | `experiments/boilerplate-B18/README.md`, `experiments/boilerplate-B19/README.md`, `experiments/boilerplate-B21/README.md` |
| Original survey inventories | `boilerplate-sources/survey-01/inventory.json`, `boilerplate-sources/survey-02/inventory.json` |
| Historical verified catalog and repository discovery queue | `boilerplate/catalog.json`, `boilerplate-sources/github-template-leads-01.json` |

The KDevelop survey used the host’s installed templates under `/usr/share/kdevappwizard/templates`.

The separate reference-pack benchmark kept its full question sets and answer transcripts under `~/Downloads/unllm-corpus-sources/bench/audit/`. The two runs summarized in the [pack evaluation](PACKS.md#reference-pack-evaluation) are `cli-corpus50b-before.jsonl` and `cli-corpus50b-after-resident.jsonl`, both scored against `corpus50b.tsv`.

## Run an eligibility transfer request

After setting the corpus and tool paths above, run one frozen English request through the default pipeline. The acceptance runner reads three visible fixtures. The last command scores the resulting executable on the two withheld fixtures.

```sh
export TRANSFER_CASE=studio-eligible-first
suite="$PWD/experiments/boilerplate/stress/grounded-reports"
work=$(mktemp -d)
jq -ej --arg id "$TRANSFER_CASE" '.cases[$id].request' "$suite/eligibility-transfer.json" > "$work/request.txt"
experiments/boilerplate/integrated/run.sh "$work/request.txt" "$work/run" "$PWD/build/native/brick-report-check"
cat "$work/run/result.json"
if [ -x "$work/run/project/converter" ]; then
  mkdir "$work/held"
  BRICK_COMPONENT_CATALOG="$(jq -er .catalog "$work/run/planning-config.json")" \
    "$PWD/build/native/brick-report-check" "$work/run/project/converter" "$work/held" held
fi
```

### Pinned Tantivy comparator for research

The installed package builds its search implementation from `src/search/ranked.cpp`. H0 and the miner H1 comparison also use the original Tantivy indexer and static library. Existing developer builds still resolve them under `search/target/release`. To recreate the reference with an existing Cargo dependency cache, from the main checkout run the following in a shell. The scratch path must be outside both source trees.

```sh
ref=$(mktemp -d "${TMPDIR:-/tmp}/unllm-tantivy-ref-XXXXXXXX")
git archive 22ea5a8f49b156ceb63847afe7265d070e94b5aa search | tar -x -C "$ref"
cargo build --release --locked --offline --manifest-path "$ref/search/Cargo.toml" --target-dir "$ref/target"
export UNLLM_TANTIVY_REFERENCE_DIR="$ref/target/release"
```

The reference uses Tantivy 0.26.2. Preserve the library and indexer hashes with any replay. A checkout with incomplete Git history needs the pinned revision from the verified history bundle described in the [source transition](CPP_SOURCE_TRANSITION.md).
