# B40 · Can dependency parsing generalize across coding requests?

**Keep the current pipeline.** The experimental C++ interpreter delivered 15 correct programs on 39 requests, up from 13, but lost four earlier correct deliveries and introduced one new wrong delivery. It gained one of the required two distinct reserved compositions. The three-part advancement criterion was frozen before implementation. [Protocol](PROTOCOL.md) · [Per-request decisions and advancement criteria](results.json)

| Requests | Number | Reference correct | Existing interpreter correct | Full candidate correct |
|---|---:|---:|---:|---:|
| Published short cases, including two controls | 16 | 14 | 12 | 9 |
| Historical programs | 10 | 10 | 1 | 1 |
| Published path and ordering probes | 4 | 4 | 0 | 4 |
| Reserved phrasings | 3 | 3 | 0 | 0 |
| Reserved operation combinations | 4 | 4 | 0 | 1 |
| Reserved ambiguous requests | 2 | 0 | 0 | 0 |
| Total | 39 | 35 | 13 | 15 |

All 35 supported reference programs passed. The other four requests called for three clarifications and one unsupported outcome. Both interpreters asked a relevant question on two of the three ambiguities and incorrectly delivered a program on the third. Among the historical programs, URI reversal replaced build waves as the sole correct delivery.

| Arm | Correct | Wrong | Clarification | Unresolved | Wrong / delivered |
|---|---:|---:|---:|---:|---:|
| Archived B38 | 13 | 4 | 11 | 11 | 4/17 |
| Dependency-based grouping and ranking, earlier file-format and field rules | 16 | 3 | 9 | 11 | 3/19 |
| Add dependency-based file-format selection | 15 | 3 | 9 | 12 | 3/18 |
| Add joint assignment of fields | 15 | 3 | 9 | 12 | 3/18 |

The candidate gained six individual requests and lost four. The new wrong delivery was “before taking the first two lines, sort them.” It emitted a sort alone. That passed the construction example, which contained only two lines, then failed on a longer held input. The complete interpretation was already fifth in its saved ranking. For “take two, then sort,” the correct interpretation ranked fourth. For the two sort/deduplicate prompts it ranked second. The selector favored a single operation in each of these four cases. The missing JSON output format accounted for the separate build-waves regression. [Saved decisions and first points of loss](results.json)

## What transferred

- **Path ordering.** The candidate delivered all four published programs, including the two with the prerequisite stated last. Its grouping rules explicitly recognize a fronted purpose phrase with an anaphoric reference and “first.” These four known wordings check that mechanism. The reserved path task tested a different operation pair, combining filename extraction with a count bound.
- **Field assignment.** On inventory, the leading alert hypothesis correctly assigned the trigger, reset, and both threshold values. It lacked the key column, value column and emitted value. For sensors, it split one alert into two incomplete operations. For payment, it correctly assigned all three column indices and asked for the internal first-side label. Either label was permissible under this request. None of the three programs was delivered. Adding the joint binder changed candidate plans and partial assignments but changed zero final delivery verdicts across the 39 cases. [Expected fields, observed bindings, source phrases and decisions](role-and-order-traces.json)
- **File formats.** Replacing the earlier format rules recovered JSON output for URI reversal but lost JSON output for build waves and JSON input for the reserved object task. The grouping-only arm therefore solved two reserved combinations, but still lost previously correct deliveries and introduced the wrong sort-only program.

## Why the reserved combinations failed

| Reserved task | Full candidate | Isolated observation |
|---|---|---|
| Extract filenames, then take the requested number | Correct | Both operations, the count and the text output were correct. |
| List JSON keys, reverse, then calculate byte lengths | Withheld | All three operations were selected in order. The input was classified as plain text. Replaying with JSON input alone produced an executable that passed all three held fixtures. |
| List database views, then filter by prefix | Wrong delivery | The prefix operation was absent from the production shortlist. The delivered program listed every view. |
| Filter strings, deduplicate, then calculate lengths | Withheld | The winning plan omitted the filter. The exact plan was already second. Replaying it passed all three held fixtures. |

The two replays supplied information from the reference after scoring. Both are excluded from autonomous delivery counts. They isolate different losses on tasks the construction pipeline could already execute. [Control runner](diagnose.py) · [Control outputs](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B40-OYuzSV/diagnostic/results.json)

## Method and limits

The candidate parses the whole request with the installed English UDPipe model and scores groups of phrases against retrieved catalog descriptions using the existing BGE encoder. It ranks single actions and merged actions. For field assignment it extracts numeric, comparison, quoted-text, enumeration and column-position evidence, then uses SciPy's native C++ rectangular assignment solver to match evidence to named fields. An assignment with a near-tied alternative remains unresolved. We added zero catalog annotations. The candidate includes hand-authored language conventions for file descriptions, comparisons and ordering cues. It contains no dispatch on task IDs or operation names. The grouping arm changes boundary proposals and how alternative groupings are ranked together, so its gains cannot be attributed to UDPipe alone. [Candidate](candidate.cpp) · [Dependency processing](syntax.cpp) · [Field assignment](binding.hpp) · [Assignment solver](https://github.com/scipy/scipy/tree/v1.15.3/scipy/optimize/rectangular_lsap)

The same release-101 catalog, production shortlist, local pickers, C++ emitter, acceptance fixtures and deterministic wiring repair ran across arms. A network namespace isolated every interpretation and run. BGE and UDPipe used local weights. Historical requests reused their original behavioral checks. The other supported requests had a construction example plus held executable fixtures. Wrong deliveries include committed answers to ambiguous requests and outputs that passed construction but failed held checks. No delivered case awaited adjudication.

The experiment author designed the reserved material and the fixture oracle. The four complete combinations were sampled from a fixed phrase bank before baseline measurement, and the frozen candidate received only the request, retrieved outcomes and catalog. These nine reserved requests support a small engineering comparison. Independent users have yet to evaluate the interpreter.

**Next experiment.** Compare the existing selector against one that requires evidence for every requested action and for both file formats before choosing a plan. Keep the candidate pools and executable checks fixed first, so we can see what selection alone recovers. Measure dropped actions, silent wrong deliveries and excessive clarification together. Use a new reserved cohort for any promotion decision. The missing database filter is a separate retrieval failure.

## Reproduction

A second full candidate run in a fresh directory reproduced all 39 decision hashes and the complete results file byte for byte. [Replay results](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B40-OYuzSV/replay/results.json)

Run `./reproduce.sh NEW_EMPTY_DIRECTORY` from this folder with the USB corpus, B38 archive, native build, BGE weights, UDPipe 1.4 development files and ICU available. Python supplies the experimental harness and fixture oracle. The interpreter itself is C++. The cohort SHA-256 is `1c2a2a68ff3704ef51e0c3b1456189580d0b23998cfd257de3d2b73c8f511949`. The frozen pre-format source and published formatted source compiled to byte-identical binaries on this machine. [Cohort generator](cohort.py) · [Raw runs, compiled programs and manifests](/run/media/whisper/UNLLM_CORPUS/unllm/experiments/boilerplate-B40-OYuzSV)
