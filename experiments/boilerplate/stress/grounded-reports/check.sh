#!/bin/bash
# Expose the pinned bundle's shared libraries in the evaluator's read-only /usr.
# The frozen evaluator still runs the program in its own network-isolated sandbox.
set -euo pipefail
here=$(cd -- "$(dirname "$0")" && pwd)
lib=${BRICK_COMPONENT_CATALOG:?}/runtime/duckdb/lib
if [[ ! -d $lib ]]; then exec "$here/../../../../build/native/brick-end-user-check" "$@"; fi
exec bwrap --die-with-parent --ro-bind / / --dev /dev --proc /proc \
    --bind "$2" "$2" --ro-bind "$lib" /usr/local/lib \
    --setenv LD_LIBRARY_PATH /usr/local/lib \
    "$here/../../../../build/native/brick-end-user-check" "$@"
