#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../.." && pwd)
export REAL_CORPUS=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}
work=$(realpath -e "${1:?pass a new working directory on the corpus filesystem}")
export PICKER="$REAL_CORPUS/experiments/boilerplate-B27/replay-tools/brick-picker"
export BGE_DIR=${BGE_DIR:-"$HOME/.local/share/unllm-models/bge-small-en-v1.5"} EMBEDDER="$repo/build/unllm_meaning"
export UDPIPE_MODEL=${UDPIPE_MODEL:-"$repo/.state/n16-bridge-8zw8jB/tools/ewt.udpipe"}
export PYTHONDONTWRITEBYTECODE=1 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
unset BRICK_REQUIREMENTS_FILE BRICK_LEARN_CLIENT BRICK_LEARN_DEST BRICK_COMPONENT_ROLES
cd "$here"
sha256sum PROTOCOL.md cases.json fixtures.json > "$work/cohort-replay.sha256"
if [[ -f $work/cohort.sha256 ]]; then cmp "$work/cohort.sha256" "$work/cohort-replay.sha256"; fi
mkdir -p "$work/corpus/experiments/boilerplate-B19"
ln -s "$REAL_CORPUS/experiments/boilerplate-B16" "$work/corpus/experiments/"
cp -aL "$REAL_CORPUS/experiments/boilerplate-B19/bricks" "$work/corpus/experiments/boilerplate-B19/"
for name in emit library.txt; do ln -s "$REAL_CORPUS/experiments/boilerplate-B19/$name" "$work/corpus/experiments/boilerplate-B19/"; done
printf '#!/bin/sh\nexit 1\n' > "$work/corpus/experiments/boilerplate-B19/compiler-repair"
chmod +x "$work/corpus/experiments/boilerplate-B19/compiler-repair"
for unit in interpret rewire; do c++ -std=c++17 -fPIC -O2 "$unit.cpp" -o "$work/$unit" $(pkg-config --cflags --libs Qt5Core); done
sha256sum *.cpp *.py *.sh opencode "$work/interpret" "$work/rewire" "$REAL_CORPUS/boilerplate/active/providers/contracts.json" > "$work/implementation.sha256"
net=(bwrap --unshare-net --ro-bind / / --dev /dev --proc /proc --tmpfs /tmp --bind "$work" "$work")
"${net[@]}" cat /proc/net/dev > "$work/network-interfaces.txt"
"${net[@]}" python3 run.py "$work" decide
"${net[@]}" python3 run.py "$work" score
for trial in pdf history audit report; do "${net[@]}" python3 "$trial.py" "$work"; done
