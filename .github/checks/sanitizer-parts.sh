# Run the tests of a sanitizer build, or one part of them. The scripts
# engine-sanitize.sh, engine-tsan.sh and engine-coverage.sh read this file.

# sanitizer_part <arguments>: set "part" to the part, or to nothing. The coverage
# has the parts 1 and 2. A script that sets "kind" to asan or tsan has the parts
# <k>/<n>.
sanitizer_part() {
  local form='^[12]$' usage="1|2"
  part=""
  [[ $# -eq 0 ]] && return 0
  if [[ -n "${kind:-}" ]]; then
    form='^[1-9][0-9]?/[1-9][0-9]?$'
    usage="<k>/<n>"
  fi
  if [[ $# -ne 2 || "$1" != "--part" || ! "$2" =~ $form ]] ||
     [[ "$2" == */* && "${2%/*}" -gt "${2#*/}" ]]; then
    echo "usage: [--part ${usage}]" >&2
    exit 2
  fi
  part="$2"
}

# sanitizer_tests <build> <evidence> <log>: the result is the result of ctest.
sanitizer_tests() {
  local build="$1" out="$2" log="$3" expression selection=() options=()
  local parts="$repo_root/.github/checks/sanitizer-parts.cmake"
  # The time of the same tests depends on the processor of the runner.
  { grep -m 1 "model name" /proc/cpuinfo || echo "processor: not known"; } | tee -a "$log"
  ctest --test-dir "$build" --show-only > "$out/all-tests.txt" || return 1
  if [[ -n "${kind:-}" ]]; then
    # ctest starts the longest test first, so no long test is alone at the end.
    cmake "-DCOSTS=$build/Testing/Temporary/CTestCostData.txt" "-DKIND=$kind" \
      -P "$parts" || return 1
  fi
  if [[ -n "$part" ]]; then
    [[ "$part" != */* ]] ||
      options=("-DPART=$part" "-DKIND=$kind" "-DTESTS=$out/all-tests.txt")
    expression="$(cmake -DPRINT=ON ${options[@]+"${options[@]}"} -P "$parts")" || return 1
    [[ -n "$expression" ]] || return 1
    if [[ "$part" == 2 ]]; then
      selection=(--exclude-regex "$expression")
    else
      selection=(--tests-regex "$expression")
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
  [[ -z "$part" ]] || options=("-DPART=$part" "-DKIND=${kind:-}" "-DTESTS=$out/all-tests.txt")
  cmake "-DJUNIT=$out/junit.xml" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
    ${options[@]+"${options[@]}"} "-DRESULT=$out/junit-check.json" \
    -P "$repo_root/.github/checks/check-junit.cmake"
}
