#!/usr/bin/env bash
# Reject dirty working trees and revision mismatches before an evidence runner
# records results. On success print the commit revision, tree hash and clean
# state so logs and result files bind evidence to the exact checkout.
# Usage: revision-guard.sh <repo_root> [expected_revision] [log_path]
set -euo pipefail

root="${1:-}"
expected="${2:-}"
log_path="${3:-}"

fail_guard() {
  local message="$1"
  printf '%s\n' "$message" >&2
  if [[ -n "$log_path" ]]; then
    printf '%s\n' "$message" >> "$log_path" || true
  fi
  exit 1
}

if [[ -z "$root" || ! -d "$root" ]]; then
  fail_guard "revision guard: repository root is missing: ${root}"
fi
cd "$root"
if ! command -v git >/dev/null 2>&1; then
  fail_guard "revision guard: git is required to bind evidence to a revision"
fi
revision="$(git rev-parse --verify "HEAD^{commit}" 2>/dev/null)" ||
  fail_guard "revision guard: cannot resolve HEAD commit"
tree="$(git rev-parse --verify "HEAD^{tree}" 2>/dev/null)" ||
  fail_guard "revision guard: cannot resolve HEAD tree"
if ! dirty="$(git status --porcelain=v1 --untracked-files=normal 2>/dev/null)"; then
  fail_guard "revision guard: git status failed"
fi
if [[ -n "$dirty" ]]; then
  message="revision guard: dirty working tree cannot be attributed to ${revision}"
  printf '%s\n' "$message" >&2
  shown=0
  while IFS= read -r line; do
    [[ -n "$line" ]] || continue
    printf '  %s\n' "$line" >&2
    shown=$((shown + 1))
    if [[ "$shown" -ge 20 ]]; then
      printf '  ...\n' >&2
      break
    fi
  done <<< "$dirty"
  if [[ -n "$log_path" ]]; then
    printf '%s\n' "$message" >> "$log_path" || true
  fi
  exit 1
fi
if [[ -n "$expected" && "$revision" != "$expected" ]]; then
  fail_guard "revision guard: checked-out revision ${revision} is not candidate revision ${expected}"
fi
printf 'revision=%s\ntree=%s\nworktree=clean\n' "$revision" "$tree"
if [[ -n "$log_path" ]]; then
  printf 'revision=%s\ntree=%s\nworktree=clean\n' "$revision" "$tree" >> "$log_path"
fi
