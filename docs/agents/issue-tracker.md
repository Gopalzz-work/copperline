# Issue tracker: GitHub

Store issues and specifications in GitHub Issues.

Repository: <https://github.com/Gopalzz-work/copperline>

Use the `gh` CLI for all operations.

## Repository selection

Before creating the first issue in a session, run:

`gh repo view --json nameWithOwner`

Confirm that the target is `Gopalzz-work/copperline`.
Stop if the target differs.

## Issue operations

- Create: `gh issue create --title "..." --body "..."`
- Read: `gh issue view <number> --json number,title,body,labels,comments`
- List: `gh issue list --state open`
- Comment: `gh issue comment <number> --body "..."`
- Add a label: `gh issue edit <number> --add-label "..."`
- Remove a label: `gh issue edit <number> --remove-label "..."`

Post an explanation before closing an issue.
Then run `gh issue close <number>`.

## Sub-issues and dependencies

Use native GitHub sub-issues and dependencies.

- Create a child: `gh issue create --parent <parent> ...`
- Link a child: `gh issue edit <parent> --add-sub-issue <child>`
- Add a blocker: `gh issue edit <child> --add-blocked-by <blocker>`

Count open blockers with:

`gh api repos/{owner}/{repo}/issues/<number> --jq .issue_dependencies_summary.blocked_by`

GitHub reports an issue as unblocked when its blockers are closed. For Phase 1 scheduling only,
the coordinator can also use a [verified integration dependency](../../.agents/skills/copperline-spec/progress.md).
Never close an issue or remove a dependency just to release a dependent ticket.

Phase 1 requires native GitHub sub-issues and dependencies for dispatch and for active ticket checks.
If GitHub cannot supply the complete graph, pause affected work until the native links can be verified.
Issue text is not scheduling evidence.

Outside Phase 1 only, if native relationships are unavailable, use these lines at the start of the issue body:

- `Part of #<parent>`
- `Blocked by: #<number>, #<number>`

## Pull requests as a triage surface

**PRs as a request surface: no.**

## Publishing and fetching

When a skill requests publication, create a GitHub issue.
When a skill requests a ticket, read the corresponding issue.

## Wayfinding operations

- Map: Create an issue with the `wayfinder:map` label.
- Children: Create one sub-issue per ticket.
- Types: Use `wayfinder:research`, `wayfinder:prototype`,
  `wayfinder:grilling` or `wayfinder:task`.
- Selection: Select the first open, unblocked and unassigned
  child in map order.
- Claim: Run `gh issue edit <number> --add-assignee @me`
  before starting work.
- Resolve: Post the answer as a comment. Close the issue.
  Add a summary and link to the map's decisions.
