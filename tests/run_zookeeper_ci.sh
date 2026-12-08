#!/usr/bin/env bash
set -euo pipefail

build_dir=$(cd "${1:-build}" && pwd)
work_dir=$(mktemp -d "$build_dir/zookeeper-ci.XXXXXX")
zk_port=22181
rpc_port=19309
ensemble="127.0.0.1:$zk_port"
bin="$build_dir/bin"
zk_pid=""
echo_pid=""
client_log="$work_dir/client.log"
server_log="$work_dir/echo.log"
zk_log="$work_dir/zookeeper.log"

cleanup() {
    local status=$?
    if [[ -n "$echo_pid" ]]; then
        kill -CONT "$echo_pid" 2>/dev/null || true
        kill -TERM "$echo_pid" 2>/dev/null || true
        wait "$echo_pid" 2>/dev/null || true
    fi
    if [[ -n "$zk_pid" ]]; then
        kill -TERM "$zk_pid" 2>/dev/null || true
        wait "$zk_pid" 2>/dev/null || true
    fi
    if (( status != 0 )); then
        for log in "$zk_log" "$server_log" "$client_log"; do
            if [[ -f "$log" ]]; then
                printf '\n%s\n' "$log"
                tail -n 65 "$log"
            fi
        done
    fi
}
trap cleanup EXIT

mkdir -p "$work_dir/data"
cat >"$work_dir/zoo.cfg" <<EOF
tickTime=1000
dataDir=$work_dir/data
clientPort=$zk_port
clientPortAddress=127.0.0.1
admin.enableServer=false
4lw.commands.whitelist=ruok
EOF
JMXDISABLE=true ZOO_LOG_DIR="$work_dir" \
    /usr/share/zookeeper/bin/zkServer.sh start-foreground "$work_dir/zoo.cfg" >"$zk_log" 2>&1 &
zk_pid=$!

wait_for_zookeeper() {
    for attempt in {1..50}; do
        if (
            exec 3<>/dev/tcp/127.0.0.1/"$zk_port" &&
            printf ruok >&3 &&
            IFS= read -r -N 4 -t 1 reply <&3 &&
            [[ "$reply" == imok ]]
        ) 2>/dev/null; then
            return 0
        fi
        kill -0 "$zk_pid" 2>/dev/null || return 1
        sleep 0.2
    done
    return 1
}
wait_for_zookeeper
printf 'ZooKeeper ready at %s\n' "$ensemble"
cmake -E chdir "$build_dir" ctest --output-on-failure --verbose

"$bin/rpc_echo_server" --zk "$ensemble" "$rpc_port" >"$server_log" 2>&1 &
echo_pid=$!
ready_line="Echo server listening at 127.0.0.1:$rpc_port"
for attempt in {1..60}; do
    if grep -Fxq "$ready_line" "$server_log"; then
        break
    fi
    kill -0 "$echo_pid" 2>/dev/null || exit 1
    sleep 0.1
done
grep -Fxq "$ready_line" "$server_log"

probe_echo() {
    timeout 2s "$bin/rpc_echo_client" --timeout-ms 1200 --zk "$ensemble" "$1" >"$client_log" 2>&1
}
no_instances() {
    grep -Fxq 'Echo failed: Resolve service: No live instances for bridgerpc.example.EchoService' "$client_log"
}

probe_echo 'discovered before expiry'
grep -Fx 'Echo response: discovered before expiry' "$client_log"

# Pause only this test's publisher so the real ZooKeeper server expires its session.
kill -STOP "$echo_pid"
expired=false
for attempt in {1..18}; do
    if ! probe_echo 'waiting for session expiry' && no_instances; then
        expired=true
        break
    fi
    sleep 0.2
done
[[ "$expired" == true ]]
printf 'ZooKeeper removed the instance after session expiry.\n'

kill -CONT "$echo_pid"
recovered=false
for attempt in {1..40}; do
    if probe_echo 'discovered after expiry' &&
       grep -Fxq 'Echo response: discovered after expiry' "$client_log"; then
        recovered=true
        break
    fi
    sleep 0.2
done
[[ "$recovered" == true ]]
grep -Fxq 'ZooKeeper session expired; opening a new publication session.' "$server_log"
grep -Fx 'Echo response: discovered after expiry' "$client_log"

kill -TERM "$echo_pid"
wait "$echo_pid"
echo_pid=""
if probe_echo 'checking graceful close' || ! no_instances; then
    exit 1
fi
printf 'ZooKeeper removed the instance on graceful server shutdown.\n'
