#!/bin/bash
set -euo pipefail
: "${CHECK_CASE:?Select A (JPG) or B (PDF) for the evaluation harness only}"
here=$(cd -- "$(dirname -- "$0")" && pwd)
fixtures=${CORPUS_ROOT:-/run/media/whisper/UNLLM_CORPUS/unllm}/experiments/boilerplate-B16/fixtures
exec "$here/../../../build/native/brick-converter-check" "$CHECK_CASE" "$fixtures" "$1" "$2/checks/run/$CHECK_CASE-suite"
