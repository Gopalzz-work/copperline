#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
set -eu
# The verifier canonicalizes /tmp (normally /private/tmp on macOS).
workspace_root=$(cd -P /tmp && pwd -P)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
physical=$(cd -P "$tmp" && pwd -P)
export MARKERS="$physical"
export PATH="$tmp:$PATH"
touch "$tmp/CMakeLists.txt" "$tmp/main.c"
printf '%s\n' '{"fuzz":{"target":"upload","binary":"fake","runs":10}}' > "$tmp/.c-cpp.json"
# A fake tool, never an upload. Fail if an unrelated instrumented target authorizes a build.
# shellcheck disable=SC2016 # Expand these variables only when the stub runs.
printf '%s\n' '#!/bin/sh' '
if [ "$1" = "--version" ]; then
    if [ "$CASE" = group ]; then
        (/bin/sleep 1; /usr/bin/touch "$MARKERS/late") &
    fi
    echo boundary-tool
    exit 0
fi
if [ "$1" = "--build" ]; then
    touch "$MARKERS/unintended"
    exit 1
fi
mkdir "$4"
case "$CASE" in
    fifo) mkfifo "$4/compile_commands.json" ;;
    target) printf "[{\"file\":\"%s/main.c\",\"command\":\"cc -fsanitize=fuzzer\",\"output\":\"CMakeFiles/other.dir/main.c.o\"}]" "$MARKERS" > "$4/compile_commands.json" ;;
esac
' > "$tmp/cmake"
chmod +x "$tmp/cmake"
for CASE in success target group fifo; do
    export CASE
    if [ "$CASE" = success ] || [ "$CASE" = group ]; then
        # Require a successful launch both with and without a background child.
        PATH="$tmp" ARDUINO_CLI='' "$1" doctor > "$tmp/report"
        grep -Eq '^cmake +PASS +boundary-tool' "$tmp/report"
    else
        rc=0
        "$1" fuzz --project "$tmp" > "$tmp/report" || rc=$?
        test "$rc" = 1
    fi
    run=$(awk '/^Report: / {print $2}' "$tmp/report")
    case "$run" in
        "$workspace_root"/c-cpp-??????/report.json) rm -rf -- "${run%/report.json}" ;;
        *) exit 1 ;;
    esac
    test ! -e "$tmp/unintended"
done
sleep 2
test ! -e "$tmp/late"
