#!/bin/sh
# Send SIGTERM to an installed server while its kicad-cli stub hangs. The server
# must end by the signal, and the worker of the stub must also end.
# Usage: mcp_signal.sh CLI ROOT INPUT WORKER_PID_FILE
PATH=/usr/bin:/bin
export PATH
"$1" mcp --root "$2" < "$3" > /dev/null &
server=$!
tries=0
while [ ! -s "$4" ] && [ "$tries" -lt 5 ]; do
  sleep 1
  tries=$((tries + 1))
done
if [ ! -s "$4" ]; then
  echo "the stub did not start" >&2
  kill -KILL "$server"
  exit 1
fi
worker=$(cat "$4")
kill -TERM "$server"
wait "$server"
status=$?
if [ "$status" -ne 143 ]; then
  echo "server status $status" >&2
  exit 1
fi
tries=0
while [ "$tries" -lt 10 ]; do
  # A zombie is not a live process.
  state=$(ps -o stat= -p "$worker" 2>/dev/null | tr -d ' ')
  case "$state" in
    ""|Z*) exit 0 ;;
    *) sleep 1 ;;
  esac
  tries=$((tries + 1))
done
echo "the worker $worker did not end: $state" >&2
exit 1
