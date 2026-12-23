#!/usr/bin/env bash
# Measure the time to open a board and to answer questions about it.
# Usage: board-speed.sh <copperline-board-speed> [<large-board.kicad_pcb>]
#
# The first board is the 500-part panel of the Phase 2 specification. The
# optional board is the 1,125-part demonstration board of KiCad
# (demos/jetson-agx-thor-baseboard), saved by the tested KiCad. Each open runs in
# a new process after the board leaves the file cache, and the time of the
# process is part of the measurement. The limits are 1 s for the panel, 5 s for
# the large board and 10 ms for an answer, each for 95 of 100 measurements.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
speed="$(realpath -- "${1:?Usage: board-speed.sh <copperline-board-speed> [<large-board>]}")"
large="${2:-}"
out="$repo_root/evidence/board-speed"
rm -rf -- "$out"
mkdir -p "$out"

fail() {
  echo "board speed failure: $*" >&2
  exit 1
}
for tool in awk dd fincore jq sort; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool is missing: ${tool}"
done
[[ -x "$speed" ]] || fail "the program is not executable: ${speed}"
work="$(mktemp -d "$out/work.XXXXXX")"
cleanup() { rm -rf -- "$work"; }
trap cleanup EXIT

# Remove the file from the cache and prove it.
evict() {
  local left
  dd of="$1" oflag=nocache conv=notrunc,fdatasync count=0 status=none
  left="$(fincore --bytes --noheadings --output RES "$1" | tr -d ' ')"
  [[ "$left" = 0 ]] || fail "${left} bytes of $1 stay in the file cache"
}

# measure <name> <board> <opens> <open-limit-ms>
measure() {
  local name="$1" board="$2" opens="$3" limit="$4" start end i
  : > "$work/opens"
  for ((i = 0; i < opens; i++)); do
    evict "$board"
    start="$(date +%s%N)"
    "$speed" open "$board" > "$work/inside" || fail "cannot open ${name}"
    end="$(date +%s%N)"
    echo "$(((end - start) / 1000)) $(cat "$work/inside")" >> "$work/opens"
  done
  "$speed" ask "$board" "$work/reply.json" > "$work/answers" \
    || { cat "$work/answers" >&2; fail "an answer about ${name} is missing or too slow"; }
  jq -s . "$work/answers" > "$work/answers.json"
  sort -n "$work/opens" | awk -v name="$name" -v limit="$limit" '
    { total[NR] = $1 }
    END { rank = int((NR * 95 + 99) / 100)
          printf "{\"board\": \"%s\", \"opens\": %d, \"open_p50_ms\": %.1f, ", name, NR,
            total[int((NR + 1) / 2)] / 1000
          printf "\"open_p95_ms\": %.1f, \"open_max_ms\": %.1f, \"open_limit_ms\": %d}\n",
            total[rank] / 1000, total[NR] / 1000, limit }' \
    | jq --argjson bytes "$(stat -c %s "$board")" --slurpfile answers "$work/answers.json" \
      '. + {bytes: $bytes, answer_limit_us: 10000, answers: $answers[0]}' >> "$work/results"
}

"$speed" panel "$work/panel.kicad_pcb" > "$work/limits" || fail "cannot write the panel"
jq -e '.build == "normal" and .open_us == 1000000 and .answer_us == 10000' "$work/limits" \
  > /dev/null || fail "the program has a sanitizer or other limits: $(cat "$work/limits")"
measure "500-part panel" "$work/panel.kicad_pcb" 40 1000
if [[ -n "$large" ]]; then
  cp -- "$large" "$work/large.kicad_pcb"
  measure "$(basename "$large" .kicad_pcb)" "$work/large.kicad_pcb" 20 5000
fi

jq -s --arg revision "$(git -C "$repo_root" rev-parse HEAD)" \
  --arg state "$(git -C "$repo_root" status --porcelain | head -c 1 | sed 's/.*/changed/')" \
  --arg cpu "$(sed -n 's/^model name[^:]*: //p' /proc/cpuinfo | head -n 1)" \
  --argjson cores "$(nproc)" \
  --argjson memory "$(awk '/^MemTotal/ {print $2 * 1024}' /proc/meminfo)" \
  --arg kernel "$(uname -sr)" \
  '{schema: "copperline.board-speed.v1", ok: true, revision: $revision,
    worktree: (if $state == "" then "clean" else $state end),
    machine: {cpu: $cpu, cores: $cores, memory_bytes: $memory, kernel: $kernel},
    boards: .}' "$work/results" > "$out/result.json"
jq -e '(.boards | length) > 0 and ([.boards[] | .open_p95_ms <= .open_limit_ms
    and (.answers | length) == 6
    and ([.answers[] | .samples > 0 and .p95_us <= 10000] | all)] | all)' \
  "$out/result.json" > /dev/null || { cat "$out/result.json" >&2; fail "a limit is exceeded"; }
jq -r '.boards[] | "\(.board): open \(.open_p95_ms) ms, slowest answer \([.answers[].p95_us] | max) us (p95)"' \
  "$out/result.json"
echo "PASS board speed: ${out}/result.json"
