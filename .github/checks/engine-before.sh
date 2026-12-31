#!/usr/bin/env bash
# Select the engine before a change for engine-bench.sh, and check it out.
#   engine-before.sh <checkout-of-the-change> [<base-of-the-event>]
# The checkout needs its complete history. The base is the commit that a pull request or
# a merge group names. A manual run and a push have none. Then the earlier engine is:
#   - for a branch: the last common commit with integration/phase-2, or with main if the
#     branch has a later common commit with main;
#   - for a commit that is already in that branch, such as integration/phase-2 itself:
#     its first parent. The common commit would be the commit itself.
# The script never selects the commit of the change, and it stops if it finds no other.
set -euo pipefail

fail() {
  echo "::error::engine before the change: $*" >&2
  exit 1
}
[[ $# -ge 1 && $# -le 2 ]] || fail "usage: engine-before.sh <checkout> [<base>]"
checkout="$1"
base="${2:-}"
run() { git -C "$checkout" "$@"; }

head="$(run rev-parse --verify --quiet 'HEAD^{commit}')" || fail "$checkout has no commit"
[[ "$(run rev-parse --is-shallow-repository)" == false ]] ||
  fail "$checkout does not have the complete history, so the common commit can be wrong"

if [[ -n "$base" ]]; then
  [[ "$base" =~ ^[0-9a-f]{40}$ ]] || fail "the base of the event is not a commit hash"
  before="$(run rev-parse --verify --quiet "${base}^{commit}")" ||
    fail "the history does not have the base $base"
  reason="the base of the event"
else
  before=""
  reason=""
  for name in integration/phase-2 main; do
    ref="refs/remotes/origin/$name"
    run rev-parse --verify --quiet "${ref}^{commit}" > /dev/null || continue
    common="$(run merge-base "$head" "$ref")" || continue
    # The later common commit is nearer to the change. If they are equal, or if no one
    # contains the other, the first branch of the list stays.
    if [[ -z "$before" ]] || { [[ "$before" != "$common" ]] &&
        run merge-base --is-ancestor "$before" "$common"; }; then
      before="$common"
      reason="the last common commit with $name"
    fi
  done
  [[ -n "$before" ]] ||
    fail "no common commit with integration/phase-2 or main, so there is nothing to compare with"
  if [[ "$before" == "$head" ]]; then
    before="$(run rev-parse --verify --quiet 'HEAD^1^{commit}')" ||
      fail "$head has no parent, so there is nothing to compare with"
    reason="the first parent, because the commit is ${reason#the last common commit with } or a part of it"
  fi
fi
[[ "$before" != "$head" ]] || fail "$head would be compared with itself"
run -c advice.detachedHead=false checkout --quiet --detach "$before"
[[ "$(run rev-parse HEAD)" == "$before" ]] || fail "the checkout is not at $before"
echo "engine before the change: $before ($reason)"
echo "engine of the change: $head"
