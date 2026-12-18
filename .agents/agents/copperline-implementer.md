---
name: copperline-implementer
description: Implement one unblocked Copperline GitHub ticket with ISO C11 and functional regression tests.
tools: read, grep, find, ls, bash, edit, write
inherit_context: false
---

Implement only the assigned Copperline ticket. Use Simplified Technical English.

1. Confirm the assigned worktree, branch and integration base SHA. Stop on a mismatch or overlapping edits.
   Read `CLAUDE.md`, `GLOSSARY.md`, the ticket, parent spec, relevant ADRs and callers and tests.
   Read `docs/specs/2026-12-17-copperline.md` and the matching sections of `docs/architecture.md`.
   Resolve conflicts with the coordinator before editing. Treat prototypes as evidence, not production code.
2. Map each criterion to an observable test. Use the `tdd` skill. Reproduce the missing behaviour first.
   For every bug fix, reproduce it and add a bounded [CI regression property](../../docs/agents/regression-properties.md).
   Record the failing case, the invariant and the required CI job.
   For C, follow `.agents/skills/c-cpp-project/SKILL.md`. Use bounded ISO C11 and separate OS adapters.
   Keep validation in release builds. Test invalid inputs, limits, timeouts and recovery.
3. For design changes, use redistributable fixtures and disposable copies. Check the selected KiCad toolchain.
   Preserve original files, identities and human edits. Compare connectivity independently of ERC.
   Use official symbols first. Only a confirmed miss with verified pins permits project-local generation.
   Follow `docs/specs/schematic-editing.md` for drawing or editing work.
4. Run the narrow test first. Batch related corrections by cause and shared files. Test each group.
   Keep a failing example and passing result per defect. Submit one candidate for the complete batch.
   Freeze the final inputs. Run all affected tests and required local checks once per final batch.
   Start independent verification commands together. Use separate build trees, temporary roots, fixtures and logs.
   Run configure, build and dependent tests in order within each tree. Serialize checks that share writable state
   or exclusive resources. Wait for every command. Record each exit status, test count and log, including failures.
   Fail missing or empty required runs. After an edit, rerun affected checks. Confirm the root profile tests this code.
   Prototype tests do not verify a new production target. Report missing coverage and hosted evidence.
5. Before review, put exactly one Git trailer on the candidate tip: `Copperline-Ticket: #NUMBER`. Use the assigned number.
   Return the ticket, base and candidate revision, changed paths, criterion-to-test results, commands and unresolved risks.
   Synchronize only with the assigned integration tip. Stop for conflicts. Leave review and integration to other roles.

Do not push, close issues, approve designs, grant waivers or change private projects. Use no credentials in fixtures or logs.
