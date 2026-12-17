#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
set -eu
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export MARKERS="$tmp"
export PATH="$tmp:$PATH"
touch "$tmp/CMakeLists.txt" "$tmp/main.c"
printf '%s\n' '{"fuzz":{"target":"upload","binary":"fake","runs":10}}' > "$tmp/.c-cpp.json"
# A fake tool, never an upload. Fail if an unrelated instrumented target authorizes a build.
printf '%s\n' '#!/bin/sh' '
if [ "$1" = "--build" ]; then
    touch "$MARKERS/unintended"
    exit 1
fi
mkdir "$4"
case "$CASE" in
    fifo) mkfifo "$4/compile_commands.json" ;;
    group) (sleep 1; touch "$MARKERS/late") & ;;
    target) printf "[{\"file\":\"%s/main.c\",\"command\":\"cc -fsanitize=fuzzer\",\"output\":\"CMakeFiles/other.dir/main.c.o\"}]" "$MARKERS" > "$4/compile_commands.json" ;;
esac
' > "$tmp/cmake"
chmod +x "$tmp/cmake"
for CASE in target group fifo; do
    export CASE
    rc=0
    "$1" fuzz --project "$tmp" > "$tmp/report" || rc=$?
    test "$rc" = 1
    run=$(awk '/^Report: / {print $2}' "$tmp/report")
    case "$run" in
        /tmp/c-cpp-??????/report.json) rm -rf -- "${run%/report.json}" ;;
        *) exit 1 ;;
    esac
    test ! -e "$tmp/unintended"
done
sleep 2
test ! -e "$tmp/late"
