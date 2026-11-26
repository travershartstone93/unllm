#!/bin/sh
# Launch a Python output explicitly requested by the caller.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
worker="$root/build/native/unllm_symbolic_worker"
target=${UNLLM_PYTHON_TARGET:-/usr/bin/python3}
: "${1:?Supply a typed specification}"
source_file=$(jq -cn --slurpfile spec "$1" '{spec:$spec[0],language:"python",emit_only:true}' |
    "$worker" "$root" "${UNLLM_FACT_DB:-$root/.state/facts.sqlite}" "$root/build/native/unllm_logic_worker" |
    jq -er 'select(.status=="emitted") | .source')
exec "$target" "$source_file"
