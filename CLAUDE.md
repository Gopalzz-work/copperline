# Copperline

A Python-free KiCad engine for AI agents.

License: GPL-3.0-or-later.

## Session and build

Read `docs/HANDOFF.md` for the current state and `docs/README.md` for the design index.
The C11 programs in `prototype/` are experiments. They are not the production CLI.
Start production work from the approved issue, not by merging the prototype branch.
See `README.md` for dependencies and `prototype/README.md` for the KiCad trial.

Run from the repository root in Git Bash:

```sh
cmake -S prototype -B prototype/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc
cmake --build prototype/build
ctest --test-dir prototype/build --no-tests=error --output-on-failure
bun --no-install prototype/kicad.mjs
```

Run `bun --no-install prototype/dual-trial.mjs --probe` separately for real KiCad integration.
Use `c-cpp local --project .` from the rebuilt snapshot for local C11 verification.
The root `.c-cpp.json` selects functional tests only. Do not run the hosted pipeline on this PC by default.
Report the GitHub-hosted checks and human reviews separately. A local pass does not authorize a merge.
Keep local credentials, project copies and generated reports out of Git.

## Agent skills

### Implement or review the spec

For `/implement-spec`, `/skill:implement-spec`, or a Copperline ticket review, read `.agents/skills/copperline-spec/SKILL.md` first.
Use `copperline-implementer` for each ticket and fix. Use a fresh, read-only `copperline-reviewer` for each candidate and the integration diff.
Stop if either required role is unavailable. Keep the coordinator separate from the reviewer.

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
