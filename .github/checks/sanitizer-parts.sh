# Run the tests of a sanitizer build, or one of the two parts of them. The scripts
# engine-sanitize.sh, engine-tsan.sh and engine-coverage.sh read this file.

# sanitizer_part <arguments>: set "part" to 1, 2 or nothing.
sanitizer_part() {
  part=""
  [[ $# -eq 0 ]] && return 0
  if [[ $# -ne 2 || "$1" != "--part" || ! "$2" =~ ^[12]$ ]]; then
    echo "usage: [--part 1|2]" >&2
    exit 2
  fi
  part="$2"
}

# sanitizer_tests <build> <evidence> <log>: the result is the result of ctest.
sanitizer_tests() {
  local build="$1" out="$2" log="$3" expression selection=()
  # The time of the same tests depends on the processor of the runner.
  { grep -m 1 "model name" /proc/cpuinfo || echo "processor: not known"; } | tee -a "$log"
  ctest --test-dir "$build" --show-only > "$out/all-tests.txt" || return 1
  if [[ -n "$part" ]]; then
    expression="$(cmake -DPRINT=ON -P "$repo_root/.github/checks/sanitizer-parts.cmake")" || return 1
    [[ -n "$expression" ]] || return 1
    if [[ "$part" == 1 ]]; then
      selection=(--tests-regex "$expression")
    else
      selection=(--exclude-regex "$expression")
    fi
  fi
  # Four tests at a time, because a hosted runner has four processors. One after the
  # other, the tests with ASan needed 23 minutes.
  ctest --test-dir "$build" --parallel 4 --no-tests=error --output-on-failure \
    --output-junit "$out/junit.xml" ${selection[@]+"${selection[@]}"} 2>&1 | tee -a "$log"
  return "${PIPESTATUS[0]}"
}

# sanitizer_check <evidence>: require each mandatory test. With a part, the report
# must have the tests of this part, and no other test.
sanitizer_check() {
  local out="$1" options=()
  [[ -z "$part" ]] || options=("-DPART=$part" "-DTESTS=$out/all-tests.txt")
  cmake "-DJUNIT=$out/junit.xml" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
    ${options[@]+"${options[@]}"} "-DRESULT=$out/junit-check.json" \
    -P "$repo_root/.github/checks/check-junit.cmake"
}
