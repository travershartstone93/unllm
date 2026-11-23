#!/bin/bash
# Called under the pipeline's exclusive lock after an OpenCode quota error.
set -euo pipefail
state=$1
previous_pid=$2
skip() { echo "$*" >&2; exit 1; }
[[ -z ${OPENCODE_SERVER_URL:-} ]] || skip "A server override is configured."
url=$(timeout 5 opencode service status) || skip "Could not identify the background service."
[[ $url =~ ^http://(127\.0\.0\.1|localhost|\[::1\]):([0-9]+)$ ]] || skip "Service is not on a local port."
port=${BASH_REMATCH[2]}
pid=$(jq -er '.pid | numbers' "$state/service.json") || skip "Could not identify the service process."
if [[ -n $previous_pid && $pid != "$previous_pid" ]]; then
    echo "The service was already restarted."
    exit 0
fi
timeout 5 opencode api GET /api/session/active | jq -e '.data | type=="object" and length==0' >/dev/null ||
    skip "The service has active sessions or could not confirm it was idle."
clients=$(ss -Htn state established "sport = :$port") || skip "Could not check for connected clients."
[[ -z $clients ]] || skip "The service has connected clients."
timeout 30 opencode service restart || skip "The service restart failed."
echo "Restarted the idle OpenCode service."
