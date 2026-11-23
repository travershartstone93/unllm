#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../../.." && pwd)
old=$(realpath -e "${1:?supply the archived B38 run directory}")
work=$(realpath -e "${2:?supply a new empty output directory}")
export REAL_CORPUS=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}
schema=$(realpath -e "$REAL_CORPUS/boilerplate/active/providers/contracts.json")
export PICKER="$REAL_CORPUS/experiments/boilerplate-B27/replay-tools/brick-picker"
export BGE_DIR=${BGE_DIR:-"$HOME/.local/share/unllm-models/bge-small-en-v1.5"} EMBEDDER="$repo/build/unllm_meaning"
export UDPIPE_MODEL=${UDPIPE_MODEL:-"$repo/.state/n16-bridge-8zw8jB/tools/ewt.udpipe"}
export PYTHONDONTWRITEBYTECODE=1 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
unset BRICK_REQUIREMENTS_FILE BRICK_LEARN_CLIENT BRICK_LEARN_DEST BRICK_COMPONENT_ROLES
cd "$here"
sha256sum PROTOCOL.md probes.json > "$work/cohort.sha256"
if [[ -f $work/frozen.sha256 ]]; then cmp "$work/frozen.sha256" "$work/cohort.sha256"; fi
bwrap --unshare-net --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind "$work" "$work" \
  python3 diagnose.py "$old" "$work" "$schema"
