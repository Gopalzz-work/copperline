# Copperline

A Python-free KiCad engine for AI agents.

License: GPL-3.0-or-later.

## Session and build

Read `docs/HANDOFF.md` for the current state and `docs/README.md` for the design index.
Start production work from an approved ticket and the foundation on `main`. Do not merge the prototype branch.
See `README.md` for the local verifier build. Run `build/checker/c-cpp local --project .` at the repository root.
The root `.c-cpp.json` selects functional tests only. Its initial host is the bundled verifier, not an engine.
When adding the first production target, update the local host and the hosted jobs to test that target.
The pinned prototype in the hosted workspace is a separate test fixture. Never use its results as production evidence.
Report the GitHub-hosted checks and human reviews separately. A local pass does not authorize a merge.
Keep local credentials, project copies and generated reports out of Git.

## Agent skills

### Implement or review the spec

For `/implement-spec`, `/skill:implement-spec`, or a Copperline ticket review, read `.agents/skills/copperline-spec/SKILL.md` first.
Use `copperline-implementer` for each ticket and fix. Use a fresh, read-only `copperline-reviewer` for each candidate and the integration diff.
Stop if either required role is unavailable. Keep the coordinator separate from the reviewer.

For every bug fix, follow [the CI regression property rule](docs/agents/regression-properties.md).

### Agent PRs

Use the dedicated GitHub App to open authorized agent PRs and push all branch updates, including merges from `main`.
This workstation's App is `Gopalzz-Agent-Publisher`.
Before reporting the App unavailable, check the previous session record and the external credential folder (`%USERPROFILE%/.config/gopal-agent-pr` on Windows or `~/.config/gopal-agent-pr` on POSIX) for `client-id` and `app.pem`. Never print, copy or commit those files. Check the live installation scope and access. Use a short-lived repository-scoped installation token and revoke it after the operation.
If the App is unavailable, stop. Do not publish as the human reviewer.
Leave registration, private key storage and human approval to the maintainer.

GitHub uses the base branch's `.github/CODEOWNERS` to request review from `Gopalzz-work` for all files.
When opening a non-draft PR, marking it ready or pushing a new revision, check the review requests.
If `Gopalzz-work` has neither a pending request nor an approval for the current head, request review through the App.
Do not request a review on a draft or duplicate a pending request. Report any request failure.

Require independent human approval and passing CI for the latest PR revision.
CodeRabbit is optional. Request a review only if the maintainer asks. Do not block a merge on CodeRabbit.

### Issue tracker

Use GitHub Issues in `Gopalzz-work/copperline`.
See `docs/agents/issue-tracker.md`.

### Triage labels

Use the five standard triage labels.
See `docs/agents/triage-labels.md`.

### Domain docs

Use a single-context layout with one root glossary
and architecture decision records in `docs/adr/`.
See `docs/agents/domain.md`.

## Copperline Critical C11

Use portable ISO C11 for the engine. Keep OS calls in platform adapters.
The target is Desktop. Use the Safety-critical policy in `.clang-tidy`.
For each engine change, apply the Power of Ten and review the applicable CERT C and MISRA C guidance.
Use `.agents/skills/c-cpp-project/references/c-cpp/review.md` for the manual checks.
Record exceptions, risks and test evidence. Tool results do not establish compliance.

<!-- c-cpp-setup:start -->
For project-owned C, C++ and Arduino work, read .agents/skills/c-cpp-project/SKILL.md first. Follow its rules for edits, tests and reviews.
Skip third-party code, submodules, generated and build output, and paths in .c-cpp.json exclude. Never rewrite them to satisfy these rules.
Before completing changes, run applicable checks, fix violations and report failures or missing evidence. For review only, report findings without edits.
<!-- c-cpp-setup:end -->
