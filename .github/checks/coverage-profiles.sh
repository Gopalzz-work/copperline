# Merge the coverage profiles of a run. engine-coverage.sh reads this file.
#
# The engine stops a stub at any time, for example when its output is too long. A
# stub that ends at this moment leaves a part of a profile, and llvm-profdata then
# refuses all profiles. So a stub writes no profile (copperline_stub_profile in
# CMakeLists.txt). Each other damaged profile is lost coverage, and it is an error.

# coverage_merge <directory> <list> <output>: merge each profraw file of the
# directory. llvm-profdata accepts an empty file, so this function refuses it.
coverage_merge() {
  local directory="$1" list="$2" output="$3" empty
  find "$directory" -maxdepth 1 -type f -name 'profraw-*.profraw' | sort > "$list" || return 1
  if [[ ! -s "$list" ]]; then
    echo "no coverage profile data was produced"
    return 1
  fi
  empty="$(find "$directory" -maxdepth 1 -type f -name 'profraw-*.profraw' -size 0)" || return 1
  if [[ -n "$empty" ]]; then
    printf 'a measured program left an empty profile:\n%s\n' "$empty"
    return 1
  fi
  printf 'profile files: %s\n' "$(wc -l < "$list")"
  # The names are in a file, because a command line has at most 2 MiB. The tests
  # make more than 17,000 profiles.
  llvm-profdata merge -failure-mode=any -sparse "--input-files=$list" -o "$output"
}

# coverage_self_test <build> <new directory>: no stub of the build writes a
# profile, and one damaged profile of the measured program stops the merge.
coverage_self_test() {
  local build="$1" work="$2" stub size cut stubs=0
  mkdir "$work" "$work/stub" "$work/good" || return 1
  for stub in "$build"/copperline-*-stub; do
    [[ -x "$stub" ]] || return 1
    # The answer of the stub is not important. It must end normally.
    LLVM_PROFILE_FILE="$work/stub/profraw-%p.profraw" timeout 20 "$stub" --version \
      > "$work/answer" 2>&1 < /dev/null
    if [[ $? -ge 124 ]]; then
      echo "the stub did not end: ${stub}"
      return 1
    fi
    if [[ -n "$(ls -A "$work/stub")" ]]; then
      echo "a stub writes a coverage profile: ${stub}"
      return 1
    fi
    stubs=$((stubs + 1))
  done
  for size in 1 2; do
    LLVM_PROFILE_FILE="$work/good/profraw-$size.profraw" "$build/copperline" --version \
      > "$work/answer" 2>&1 || return 1
  done
  coverage_merge "$work/good" "$work/list" "$work/merged" > "$work/answer" 2>&1 || {
    echo "two good profiles are refused"
    return 1
  }
  size="$(wc -c < "$work/good/profraw-1.profraw")"
  for cut in 0 100 4096 $((size / 2)) $((size - 8)); do
    head -c "$cut" "$work/good/profraw-1.profraw" > "$work/good/profraw-2.profraw" || return 1
    if coverage_merge "$work/good" "$work/list" "$work/merged" > "$work/answer" 2>&1; then
      echo "a profile of the measured program with ${cut} of ${size} bytes is accepted"
      return 1
    fi
  done
  rm -r -- "$work" || return 1
  echo "PASS coverage profiles: ${stubs} stubs write none, and 5 damaged profiles are refused"
}
