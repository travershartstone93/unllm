# H1b public source screening

This replay reads the original goals and gap receipts, the pinned active and
staged provider tables, the frozen inventory and published miner queue receipts.
It reads the miner's catalog of source approvals at the immutable revision in the
manifest. It reports exact edge matches, related approval records and exact job
matches. A named or installed dependency does not confer provider approval.

The first batch includes the admitted integer-sequence-count goal and a historical
gzip conversion removal. The latter is a duplicate control for the retained
`x09/decoded_text` binding. The proposed scoped decision concerns the JsonCpp
integer-array reader and the libstdc++ integer count. The current miner replay
executes previously qualified file-to-string-sequence bindings. Its admission
receipt defers an integer reader, and the sequence qualification profiles lack
an integer count rule. Review of the two source and callable scopes would still
leave qualification to the miner once those routes exist.

## Replay

Run from the source-batch checkout. Change `h1b_batch_corpus` and `h1b_batch_miner`
if the corpus and miner checkout are mounted elsewhere. The corpus must be
mounted. The miner clone must contain the manifest's pinned revision. The
compiler uses the project's native JSON, file hashing and subprocess helpers.
The build is disposable and the replay does not install packages, execute
candidate code or write to the miner checkout or catalog.

```bash
set -euo pipefail
h1b_batch_corpus=/run/media/whisper/UNLLM_CORPUS/unllm
h1b_batch_miner='/home/whisper/repo-work/brick miner'
h1b_batch_evidence="$h1b_batch_corpus/experiments/v5-h1b-source-batch-PBXhWkvX"
h1b_batch_run=$(mktemp -d "$h1b_batch_corpus/experiments/v5-h1b-source-replay-XXXXXXXX")
c++ -std=c++20 -O2 -Wall -Wextra -Werror -Iinclude \
  experiments/boilerplate/stress/v5/h1b_source_batch.cpp \
  src/symbolic/common.cpp src/symbolic/process.cpp \
  -o "$h1b_batch_run/h1b-source-batch" \
  $(pkg-config --cflags --libs json-c openssl icu-uc) -pthread
read -r h1b_batch_pin _ < "$h1b_batch_evidence/manifest.sha256"
sha256sum "$h1b_batch_run/h1b-source-batch" > "$h1b_batch_run/executable.sha256"
sha256sum experiments/boilerplate/stress/v5/h1b_source_batch.cpp \
  src/symbolic/common.cpp src/symbolic/process.cpp \
  include/unllm/symbolic/{common,process}.h include/unllm/json.h \
  "$h1b_batch_evidence/manifest.json" > "$h1b_batch_run/inputs.sha256"
"$h1b_batch_run/h1b-source-batch" "$h1b_batch_evidence/manifest.json" "$h1b_batch_pin" \
  "$h1b_batch_corpus" "$h1b_batch_miner" --verify-upstream |
  tee "$h1b_batch_run/replay.json"
cmp "$h1b_batch_run/replay.json" "$h1b_batch_evidence/online-replay.json"
rm -- "$h1b_batch_run/h1b-source-batch"
printf 'Replay passed. Receipt saved at %s\n' "$h1b_batch_run"
```

Without `--verify-upstream`, the executable replays the local screening offline.
The online flag checks the exact Git tag objects where supplied, then fetches
only the named public files into memory and verifies SHA-256. Upstream tests
provide expected behavior for source review. The replay checks their bytes.
The package and signature digests describe already cached local artifacts.
The observed signature verification is in `cached-signatures.txt`.
The selected dependency closure remains part of the proposed approval review.
