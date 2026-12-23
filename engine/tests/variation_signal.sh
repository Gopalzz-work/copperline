#!/bin/sh
# Send signals to a command while its simulator sleeps:
#   variation_signal.sh FILE SIGNALS COMMAND...
# The simulator makes FILE. SIGNALS is a list such as "INT" or "INT INT". The
# exit status is that of the command, or 128 and the number of the signal.
file=$1
signals=$2
shift 2
"$@" &
pid=$!
count=0
while [ ! -f "$file" ] && [ "$count" -lt 200 ]; do
  sleep 0.1
  count=$((count + 1))
done
for signal in $signals; do
  kill -s "$signal" "$pid" 2>/dev/null
  sleep 0.2
done
wait "$pid"
