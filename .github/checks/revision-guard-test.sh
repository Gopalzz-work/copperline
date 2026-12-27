#!/usr/bin/env bash
# Failure proofs and controls for the clean-revision evidence guard.
# Proves dirty, staged and untracked inputs fail closed, ignored build and
# evidence outputs stay accepted, and every shell evidence runner rejects a
# dirty worktree before it writes result evidence.
set -euo pipefail

script_dir="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -P "$script_dir/../.." && pwd)"
tmp_root="$(mktemp -d)"
cleanup() { rm -rf -- "$tmp_root"; }
trap cleanup EXIT

fail() {
  printf 'FAIL revision guard property: %s\n' "$*" >&2
  exit 1
}

# Build a disposable repository from the current tracked and non-ignored files.
base="$tmp_root/base"
mkdir -p "$base"
(
  cd "$repo_root"
  # "S" is a file that reuse.mjs removed, because it is no input.
  git ls-files -z -t --cached --others --exclude-standard | sed -z '/^S /d; s/^. //' | tar --null -T - -cf -
) | tar -xf - -C "$base"
git -C "$base" init -q
git -C "$base" add -A
git -C "$base" -c user.name="Copperline Property" \
  -c user.email="copperline-property@example.invalid" \
  -c commit.gpgsign=false commit -qm "revision guard fixture"
revision="$(git -C "$base" rev-parse HEAD)"
tree="$(git -C "$base" rev-parse "HEAD^{tree}")"
[[ -n "$revision" && -n "$tree" ]] || fail "fixture revision or tree is empty"

# Do not send a text through a pipe to "grep -q": grep closes the pipe at the first
# match, and pipefail then gives the failure of printf, which depends on the speed.
guard_run() {
  local copy="$1" expected="$2" log="$3"
  bash "$copy/.github/checks/revision-guard.sh" "$copy" "$expected" "$log"
}

# Clean checkout passes and reports revision, tree and clean state.
clean_log="$tmp_root/clean.log"
clean_out="$(guard_run "$base" "" "$clean_log")"
grep -Fq "revision=${revision}" <<< "$clean_out" ||
  fail "clean guard output missing revision"
grep -Fq "tree=${tree}" <<< "$clean_out" ||
  fail "clean guard output missing tree"
grep -Fq "worktree=clean" <<< "$clean_out" ||
  fail "clean guard output missing clean state"
grep -Fq "revision=${revision}" "$clean_log" ||
  fail "clean guard log missing revision"
printf 'PASS revision guard clean control: revision=%s tree=%s\n' "$revision" "$tree"

# Revision mismatch fails closed.
set +e
mismatch_out="$(guard_run "$base" "0000000000000000000000000000000000000000" "$tmp_root/mismatch.log" 2>&1)"
mismatch_rc=$?
set -e
[[ "$mismatch_rc" -ne 0 ]] || fail "revision mismatch was accepted"
grep -Fq "not candidate revision" <<< "$mismatch_out" ||
  fail "revision mismatch message missing: ${mismatch_out}"
printf 'PASS revision guard mismatch rejected\n'

expect_guard_reject() {
  local label="$1" copy="$2"
  local out_file="$tmp_root/guard-${label}.out"
  set +e
  guard_run "$copy" "" "$tmp_root/guard-${label}.log" >"$out_file" 2>&1
  local rc=$?
  set -e
  [[ "$rc" -ne 0 ]] || fail "${label}: dirty checkout was accepted"
  grep -Fq "dirty working tree" "$out_file" ||
    fail "${label}: missing dirty rejection: $(tail -n 5 "$out_file")"
  printf 'PASS revision guard rejected %s\n' "$label"
}

# Tracked modification fails closed.
dirty_tracked="$tmp_root/dirty-tracked"
cp -a -- "$base" "$dirty_tracked"
printf '\n# uncommitted tracked edit\n' >> "$dirty_tracked/LICENSE"
expect_guard_reject "tracked modification" "$dirty_tracked"

# Staged modification fails closed.
dirty_staged="$tmp_root/dirty-staged"
cp -a -- "$base" "$dirty_staged"
printf '\n# staged edit\n' >> "$dirty_staged/LICENSE"
git -C "$dirty_staged" add LICENSE
expect_guard_reject "staged modification" "$dirty_staged"

# Untracked non-ignored file fails closed.
dirty_untracked="$tmp_root/dirty-untracked"
cp -a -- "$base" "$dirty_untracked"
printf 'untracked input\n' > "$dirty_untracked/untracked-input.txt"
expect_guard_reject "untracked input" "$dirty_untracked"

# Ignored build and evidence outputs do not trip the guard.
clean_outputs="$tmp_root/clean-outputs"
cp -a -- "$base" "$clean_outputs"
mkdir -p "$clean_outputs/evidence" "$clean_outputs/build"
printf 'log\n' > "$clean_outputs/evidence/run.log"
printf 'obj\n' > "$clean_outputs/build/output.bin"
guard_run "$clean_outputs" "" "$tmp_root/ignored.log" > "$tmp_root/ignored.out" ||
  fail "ignored outputs made the guard reject a clean tree"
grep -Fq "worktree=clean" "$tmp_root/ignored.out" ||
  fail "ignored outputs control did not report clean"
printf 'PASS revision guard accepted ignored outputs\n'

# Every shell evidence runner rejects a dirty worktree before writing results.
runner_dirty="$tmp_root/runner-dirty"
cp -a -- "$base" "$runner_dirty"
printf '\n# dirty input for runner proofs\n' >> "$runner_dirty/LICENSE"

run_runner_expect_dirty() {
  local label="$1" absent="$2"
  shift 2
  local out_file="$tmp_root/runner-${label}.out"
  local rc
  set +e
  (
    cd "$runner_dirty"
    env CANDIDATE_REVISION="$revision" "$@"
  ) >"$out_file" 2>&1
  rc=$?
  set -e
  [[ "$rc" -ne 0 ]] || fail "runner ${label}: accepted dirty worktree"
  grep -Fq "dirty working tree" "$out_file" ||
    fail "runner ${label}: missing dirty rejection: $(tail -n 5 "$out_file")"
  [[ ! -e "$runner_dirty/$absent" ]] ||
    fail "runner ${label}: wrote evidence on dirty input: ${absent}"
  printf 'PASS dirty runner rejected: %s\n' "$label"
}

run_runner_expect_dirty "engine-matrix" "evidence/matrix/meta-Release.json" \
  bash .github/checks/engine-matrix.sh Release
run_runner_expect_dirty "engine-static" "evidence/static/result.json" \
  bash .github/checks/engine-static.sh
run_runner_expect_dirty "engine-sanitize" "evidence/sanitize/result.json" \
  bash .github/checks/engine-sanitize.sh
run_runner_expect_dirty "engine-coverage" "evidence/coverage/result.json" \
  bash .github/checks/engine-coverage.sh
run_runner_expect_dirty "engine-qualify" "evidence/qualify/result.json" \
  bash .github/checks/engine-qualify.sh
run_runner_expect_dirty "engine-tsan" "evidence/tsan/result.json" \
  bash .github/checks/engine-tsan.sh
run_runner_expect_dirty "engine-fuzz" "evidence/fuzz/result.json" \
  bash .github/checks/engine-fuzz.sh
run_runner_expect_dirty "verify" "evidence/production/manifest.json" \
  bash .github/checks/verify.sh

# Clean runner control records the exact tree hash.
clean_runner="$tmp_root/clean-runner"
cp -a -- "$base" "$clean_runner"
(
  cd "$clean_runner"
  env CANDIDATE_REVISION="$revision" bash .github/checks/engine-tsan.sh
) > "$tmp_root/clean-runner.out" 2>&1 ||
  fail "clean engine-tsan run failed: $(tail -n 5 "$tmp_root/clean-runner.out")"
grep -Fq "\"tree\":\"${tree}\"" "$clean_runner/evidence/tsan/result.json" ||
  fail "clean runner result is missing the tree hash"
grep -Fq '"worktree":"clean"' "$clean_runner/evidence/tsan/result.json" ||
  fail "clean runner result is missing the clean state"
printf 'PASS clean runner recorded tree=%s\n' "$tree"

# A runner with a wrong expected revision rejects before writing results.
mismatch_runner="$tmp_root/mismatch-runner"
cp -a -- "$base" "$mismatch_runner"
set +e
(
  cd "$mismatch_runner"
  env CANDIDATE_REVISION="0000000000000000000000000000000000000000" \
    bash .github/checks/engine-tsan.sh
) > "$tmp_root/mismatch-runner.out" 2>&1
mismatch_runner_rc=$?
set -e
[[ "$mismatch_runner_rc" -ne 0 ]] ||
  fail "runner accepted a mismatched CANDIDATE_REVISION"
grep -Fq "not candidate revision" "$tmp_root/mismatch-runner.out" ||
  fail "runner mismatch message missing"
[[ ! -e "$mismatch_runner/evidence/tsan/result.json" ]] ||
  fail "runner wrote result evidence for a mismatched revision"
printf 'PASS mismatched revision runner rejected\n'

echo "PASS revision guard properties: ${tmp_root}"
