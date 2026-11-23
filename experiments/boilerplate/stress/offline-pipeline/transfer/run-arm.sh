#!/bin/bash
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../../.." && pwd)
work=$(realpath -e "$1")
arm=$2
binary=$(realpath -e "$3")
export REAL_CORPUS=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}
old="$REAL_CORPUS/experiments/boilerplate-B38-CEpRMO"
export PICKER="$REAL_CORPUS/experiments/boilerplate-B27/replay-tools/brick-picker"
export UDPIPE_MODEL=${UDPIPE_MODEL:-"$repo/.state/n16-bridge-8zw8jB/tools/ewt.udpipe"}
export BGE_DIR=${BGE_DIR:-"$HOME/.local/share/unllm-models/bge-small-en-v1.5"} EMBEDDER="$repo/build/unllm_meaning"
export PYTHONDONTWRITEBYTECODE=1 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
unset BRICK_REQUIREMENTS_FILE BRICK_LEARN_CLIENT BRICK_LEARN_DEST BRICK_COMPONENT_ROLES
mkdir "$work/$arm"
ln -s "$binary" "$work/$arm/interpret"
ln -s "$old/rewire" "$work/$arm/rewire"
# B38's controlled corpus has compiler fix-it disabled. The emitter copies its brick sources.
ln -s "$old/corpus" "$work/$arm/corpus"
bwrap --unshare-net --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind "$work/$arm" "$work/$arm" \
    python3 "$here/trial.py" "$work/$arm"
