#!/bin/sh
# Send signals to a command while one of its programs waits:
#   variation_signal.sh FILE SIGNALS PROGRAM COMMAND...
# The program makes FILE when it waits, and this script makes FILE-continue
# after the last signal. SIGNALS is a list such as "INT" or "INT INT", "burst
# INT TERM" for each signal many times without a pause, or "ignored INT" for a
# command that starts with this signal ignored. PROGRAM is the path of the
# program, or the end of it. The exit status is that of the command, or 128 and
# the number of the signal. It is 99 if PROGRAM did not run at the signal, or if
# it runs after the end of the command.
file=$1
signals=$2
program=$3
shift 3
rm -f "$file" "$file-command" "$file-absent" "$file-continue"

# A zombie is not a live process.
alive() {
  ps -A -ww -o stat= -o args= | awk -v name="$program" '
    $1 !~ /^Z/ && substr($2, length($2) - length(name) + 1) == name { live = 1 }
    END { exit !live }'
}

pause=0.1
repeat=1
case $signals in
  "burst "*)
    signals=${signals#burst }
    pause=0
    repeat=400 ;;
  "ignored "*)
    signals=${signals#ignored }
    trap '' "$signals" ;;
esac
(
  tries=0
  while [ ! -s "$file" ] && [ "$tries" -lt 1000 ]; do
    sleep 0.02
    tries=$((tries + 1))
  done
  alive || echo absent > "$file-absent"
  command=$(cat "$file-command")
  while [ "$repeat" -gt 0 ]; do
    for signal in $signals; do
      kill -s "$signal" "$command" 2>/dev/null
      [ "$pause" = 0 ] || sleep "$pause"
    done
    repeat=$((repeat - 1))
  done
  echo continue > "$file-continue"
) &
sender=$!
# The command is not in the background, because a shell without a terminal
# starts a background command with SIGINT ignored.
sh -c 'echo $$ > "$0" && exec "$@"' "$file-command" "$@"
status=$?
wait "$sender"
if [ -f "$file-absent" ]; then
  echo "the program did not run at the signal" >&2
  exit 99
fi
tries=0
while alive; do
  if [ "$tries" -ge 30 ]; then
    echo "the program still runs" >&2
    exit 99
  fi
  sleep 0.1
  tries=$((tries + 1))
done
exit "$status"
