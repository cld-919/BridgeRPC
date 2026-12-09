#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
    printf 'Usage: bash benchmarks/run_echo.sh smoke|measure BIN_DIR\n' >&2
    exit 2
fi

mode=$1
bin_dir=$2
case "$mode" in
    smoke) port=19310 ;;
    measure) port=19311 ;;
    *)
        printf 'Expected smoke or measure, got %s\n' "$mode" >&2
        exit 2
        ;;
esac

server_log=$(mktemp)
"$bin_dir/rpc_echo_server" --quiet "$port" >"$server_log" 2>&1 &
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

if [[ "$mode" == smoke ]]; then
    timeout 15s "$bin_dir/rpc_echo_bench" "$port" 4096 4 32 8
    exit 0
fi

printf 'BENCH_ENV vcpus=%s arch=%s kernel=%s\n' "$(nproc)" "$(uname -m)" "$(uname -r)"
if [[ -r /etc/os-release ]]; then
    . /etc/os-release
    printf 'BENCH_OS %s\n' "${PRETTY_NAME:-unknown}"
fi
printf 'BENCH_RUNNER_IMAGE %s %s\n' "${ImageOS:-unknown}" "${ImageVersion:-unknown}"
awk -F ': *' '/^model name/ { print "BENCH_CPU " $2; exit }' /proc/cpuinfo
awk -F ': *' '/^MemTotal/ { print "BENCH_MEMORY " $2; exit }' /proc/meminfo

for repetition in 1 2; do
    for bytes in 64 4096; do
        for clients in 1 4; do
            printf 'BENCH_CASE repetition=%s payload_bytes=%s clients=%s\n' \
                "$repetition" "$bytes" "$clients"
            calls_per_client=$((2000 / clients))
            timeout 30s "$bin_dir/rpc_echo_bench" "$port" "$bytes" "$clients" "$calls_per_client" 50
        done
    done
done
