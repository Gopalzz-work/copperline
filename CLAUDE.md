# Copperline

A Python-free KiCad engine for AI agents.

License: GPL-3.0-or-later.

## Agent skills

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
