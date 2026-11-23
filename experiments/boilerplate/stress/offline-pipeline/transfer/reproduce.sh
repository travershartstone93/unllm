#!/bin/bash
# Replay the published comparison in a fresh directory on the mounted corpus.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../../.." && pwd)
export REAL_CORPUS=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}
work=$(realpath -e "${1:?supply an empty output directory}")
old="$REAL_CORPUS/experiments/boilerplate-B38-CEpRMO"
export PYTHONDONTWRITEBYTECODE=1 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
python3 "$here/cohort.py" "$old" "$work/cohort.json"
echo "1c2a2a68ff3704ef51e0c3b1456189580d0b23998cfd257de3d2b73c8f511949  $work/cohort.json" | sha256sum -c -
for arm in reference baseline; do
    "$here/run-arm.sh" "$work" "$arm" "$old/interpret"
done
"$here/build.sh" "$work/interpreter"
for arm in candidate grouping ports; do
    B40_VARIANT="$arm" "$here/run-arm.sh" "$work" "$arm" "$work/interpreter"
done
python3 "$here/report.py" "$work"
mkdir "$work/diagnostic"
ln -s "$old/corpus" "$work/diagnostic/corpus"
ln -s "$old/rewire" "$work/diagnostic/rewire"
export PICKER="$REAL_CORPUS/experiments/boilerplate-B27/replay-tools/brick-picker"
export BGE_DIR=${BGE_DIR:-"$HOME/.local/share/unllm-models/bge-small-en-v1.5"} EMBEDDER="$repo/build/unllm_meaning"
export UDPIPE_MODEL=${UDPIPE_MODEL:-"$repo/.state/n16-bridge-8zw8jB/tools/ewt.udpipe"}
unset BRICK_REQUIREMENTS_FILE BRICK_LEARN_CLIENT BRICK_LEARN_DEST BRICK_COMPONENT_ROLES
bwrap --unshare-net --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind "$work/diagnostic" "$work/diagnostic" \
    python3 "$here/diagnose.py" "$work/diagnostic"
