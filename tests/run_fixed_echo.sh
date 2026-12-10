#!/usr/bin/env bash
set -euo pipefail

server=$1
client=$2
port=19306
server_log=$(mktemp)
"$server" "$port" >"$server_log" 2>&1 &
server_pid=$!
cleanup() {
    local status=$?
    kill -TERM "$server_pid" 2>/dev/null || true
    wait "$server_pid" 2>/dev/null || true
    if (( status != 0 )); then
        tail -n 50 "$server_log" >&2
    fi
    rm -f -- "$server_log"
}
trap cleanup EXIT

ready_line="Echo server listening at 127.0.0.1:$port"
for attempt in {1..50}; do
    if grep -Fxq "$ready_line" "$server_log"; then
        break
    fi
    if ! kill -0 "$server_pid" 2>/dev/null; then
        break
    fi
    sleep 0.1
done
if ! grep -Fxq "$ready_line" "$server_log"; then
    printf 'Echo server did not become ready on port %s\n' "$port" >&2
    exit 1
fi

output=$(timeout 5s "$client" --timeout-ms 1200 127.0.0.1 "$port" 'hello BridgeRPC')
printf '%s\n' "$output"
test "$output" = 'Echo response: hello BridgeRPC'
