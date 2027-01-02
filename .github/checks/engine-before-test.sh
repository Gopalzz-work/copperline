#!/usr/bin/env bash
# Prove which earlier engine engine-before.sh selects, and that it never selects the
# commit of the change. Each case uses its own copy of a small repository.
# Usage: engine-before-test.sh (needs only git)
set -euo pipefail
checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
work="$(mktemp -d)"
trap 'rm -r -- "$work"' EXIT
fail() {
  echo "engine-before test failure: $*" >&2
  exit 1
}
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.invalid

origin="$work/origin"
git init --quiet --initial-branch=main "$origin"
new_commit() { # <name>: one commit on the current branch, with a tag
  git -C "$origin" commit --quiet --allow-empty -m "$1"
  git -C "$origin" tag "$1"
}
branch() { git -C "$origin" checkout --quiet -b "$1" "$2"; }
merge() { git -C "$origin" merge --quiet --no-ff -m "$2" "$1" && git -C "$origin" tag "$2"; }
new_commit root
new_commit main1
branch integration/phase-2 main1
new_commit phase1
branch ticket phase1
new_commit ticket1
new_commit ticket2
git -C "$origin" checkout --quiet integration/phase-2
new_commit phase2
branch merged phase2
new_commit merged1
git -C "$origin" checkout --quiet integration/phase-2
merge merged phase3
git -C "$origin" checkout --quiet main
new_commit main2
branch hotfix main2
new_commit hotfix1
# A name of a branch is data. It must never run.
branch '$(touch${IFS}injected)' phase3
new_commit odd1
# A ticket of phase 2 that has the newest commit of main too, and the next phase.
branch both ticket1
merge main2 both1
branch integration/phase-3 phase3
new_commit next1
branch next-ticket next1
new_commit next2
# These names are not the name of a phase.
branch integration/phase-3-trial next2
branch integration/other next2
git -C "$origin" checkout --quiet --orphan alone
new_commit alone1
hash_of() { git -C "$origin" rev-parse "$1^{commit}"; }

# select_before <name> <commit> [base]: run the script on a new clone.
select_before() {
  local name="$1" commit="$2"
  shift 2
  git clone --quiet "$origin" "$work/$name" 2> /dev/null
  git -C "$work/$name" checkout --quiet --detach "$(hash_of "$commit")"
  if [[ -n "${without:-}" ]]; then
    for ref in $without; do git -C "$work/$name" update-ref -d "refs/remotes/origin/$ref"; done
  fi
  status=0
  (cd "$work" && bash "$checks/engine-before.sh" "$name" "$@") > "$work/log" 2>&1 || status=$?
}
expect() { # <name> <commit> <expected commit> [base]
  local name="$1" commit="$2" expected="$3" got
  shift 3
  select_before "$name" "$commit" "$@"
  [[ "$status" == 0 ]] || { cat "$work/log" >&2; fail "$name: exit $status"; }
  got="$(git -C "$work/$name" rev-parse HEAD)"
  [[ "$got" == "$(hash_of "$expected")" ]] || { cat "$work/log" >&2; fail "$name: expected $expected"; }
  [[ "$got" != "$(hash_of "$commit")" ]] || fail "$name: compared with itself"
  grep -Fq "engine before the change: $got" "$work/log" || fail "$name: the log does not name the commit"
  echo "PASS engine before: $name -> $expected"
}
refuse() { # <name> <commit> <text> [base]
  local name="$1" commit="$2" text="$3"
  shift 3
  select_before "$name" "$commit" "$@"
  [[ "$status" != 0 ]] || { cat "$work/log" >&2; fail "$name: not refused"; }
  grep -Fq -- "$text" "$work/log" || { cat "$work/log" >&2; fail "$name: the message does not have '$text'"; }
  echo "PASS engine before: $name is refused"
}

expect branch-of-phase-2 ticket2 phase1
expect phase-2-merge phase3 phase2
expect phase-2-commit phase2 phase1
expect merged-branch merged1 phase2
expect branch-of-main hotfix1 main2
expect main-itself main2 main1
expect odd-name odd1 phase3
expect branch-with-main both1 phase1
expect branch-of-the-next-phase next2 next1
expect the-next-phase next1 phase3
[[ -z "$(find "$work" -name injected)" ]] || fail "the name of a branch ran as a command"
without=integration/phase-2 expect without-phase-2 hotfix1 main2
without=main expect without-main ticket2 phase1
expect pull-request ticket2 phase3 "$(hash_of phase3)"

refuse same-base ticket2 "compared with itself" "$(hash_of ticket2)"
refuse unknown-base ticket2 "does not have the base" "$(printf '1%.0s' {1..40})"
refuse base-is-a-name ticket2 "not a commit hash" main
refuse base-is-a-command ticket2 "not a commit hash" '$(touch injected)'
[[ -z "$(find "$work" -name injected)" ]] || fail "the base ran as a command"
refuse no-common-commit alone1 "no common commit"
without="integration/phase-2 integration/phase-3 main" refuse no-branches ticket2 "no common commit"
refuse first-commit root "has no parent"
git clone --quiet --depth 1 --no-single-branch "file://$origin" "$work/shallow" 2> /dev/null
if bash "$checks/engine-before.sh" "$work/shallow" > "$work/log" 2>&1; then fail "a short history is accepted"; fi
grep -Fq "complete history" "$work/log" || fail "the message about a short history is wrong"
echo "PASS engine before: a short history is refused"
echo "PASS engine-before test"
