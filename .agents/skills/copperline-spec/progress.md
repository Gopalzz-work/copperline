# Phase 1 integration progress

The coordinator owns one private `.copperline-progress.json` in the root of the integration checkout.
Never share it with ticket writers or commit it. Keep a separate checkout for each integration branch.
The record is a scheduling aid, not proof of approval. On resume, reconcile it against Git, GitHub and the review evidence.

## Record the work

Use an `integration/` branch. Set `base` to the full approved starting commit on main.
Start with empty `records`, `verifiedHead: null` and `run: null`. Example shape after verification (placeholders are not valid evidence):

```json
{
  "spec": 1,
  "branch": "integration/phase-1",
  "base": "<full base SHA>",
  "verifiedHead": "<full tested tip SHA>",
  "run": 123,
  "records": {
    "2": {
      "state": "VERIFIED",
      "updated": "<GitHub issue updated_at at review>",
      "sha": "<integrated commit SHA>",
      "review": "NO FINDINGS",
      "functional": "PASS",
      "evidence": "<review ID and functional test report location>"
    }
  }
}
```

Before review, add exactly one Git trailer to the candidate tip, for example `Copperline-Ticket: #2`.
Keep the blank line before the trailer. Use the reviewed commit as `sha`, not a later unrelated merge.
Retain its identity in the integration history. If rebasing changes the SHA, repeat testing and review.

Update the record after each transition. Use a single writer. Never accept a record from a PR or issue comment.

| State | Required evidence |
| --- | --- |
| READY | Live, open child of #1 with an eligible label and no outstanding scheduling blockers. An absent row is unscheduled. |
| IMPLEMENTING | Record the assigned branch, worktree and starting SHA before dispatch. Never double-dispatch. |
| REVIEWED | Record the current issue timestamp, exact reviewed commit, independent NO FINDINGS verdict and passing functional evidence. |
| INTEGRATED | Verify that the reviewed changes are on the integration branch. Record the reviewed SHA with the ticket trailer. Clear the previous tip and run. |
| VERIFIED | Recheck the affected criteria and review references. Record the exact current tip and successful push run ID for this branch. |
| CLOSED | After production merge, human review and required evidence, obtain permission, comment, close and confirm GitHub state. |

A changed ticket, conflicting merge, revert, affected input or new finding invalidates dependent evidence.
Return affected rows to IMPLEMENTING for corrections or READY for reassignment. Preserve previous evidence separately.
A new tip needs another successful run. Revalidate earlier rows before binding them to it.
If the record is lost, reconstruct it only from identified commits, reviews and test reports. Otherwise stop.

## Decide whether to dispatch

Run `bun --no-install .agents/skills/copperline-spec/eligibility.mjs 3` at the integration root. Substitute the requested child number.
The command is read-only. Check the returned branch and SHA before starting the worktree.
Repeat the dispatch check for unassigned work if Git or GitHub changes. Never dispatch from an error or an incomplete graph.

For IMPLEMENTING, REVIEWED, INTEGRATED or VERIFIED, use
`bun --no-install .agents/skills/copperline-spec/eligibility.mjs --refresh 3` instead.
This read-only check returns `eligible: false` even when all dependencies are satisfied.
Require exit 0, `dependenciesMet: true`, and the current branch and tip. Otherwise pause the affected work.
Do not reset a ticket to READY to check it. A refresh does not renew review or verification evidence.

A closed blocker needs no local exception. For an open blocker, require a VERIFIED sibling from the same spec,
a matching issue timestamp, review and functional evidence, and a commit after the base that is still in the tip's ancestry.
The tip must have a successful push run of the repository verification workflow and the matching GitHub Actions aggregate check.
An external dependency stays blocked. A local pass or INTEGRATED state alone cannot release work.
Never close tickets, edit dependency links or bypass main protection to advance the graph.
