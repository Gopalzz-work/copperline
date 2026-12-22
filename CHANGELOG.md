# Changelog

## Unreleased

### Added

- Defined the two-phase C11 design, the domain glossary and the Phase 1 acceptance tests. [Issue #1](https://github.com/Gopalzz-work/copperline/issues/1) tracks the work.
- Added the Safety-critical policy and functional checks for the bundled C11 verifier.
- Added GitHub-hosted checks with a separate pinned prototype fixture. These checks do not establish safety compliance.
- Added `/implement-spec` with a Copperline implementer and a separate read-only reviewer.
- Added the portable C11 `copperline inspect` command for read-only inspection of local KiCad 10 projects, with Windows and POSIX adapters, bounded parsing and subprocess timeouts. [Issue #2](https://github.com/Gopalzz-work/copperline/issues/2).
- Added the production CMake target, install rule, named CTest cases, redistributable KiCad fixtures, KiCad prerequisite checks S6/K1 and the revision-bound hosted production evidence gate with failure proofs.
- Added the portable C11 `copperline roundtrip` command for byte-preserving project copies, one child `Value` edit, toolchain-only profile recording and explicit format-conversion copies on separate directories, with K2/K3 refusal and cleanup tests. [Issue #4](https://github.com/Gopalzz-work/copperline/issues/4).
- Corrected round-trip verification gaps: project-local library/table format validation, bounded safe cleanup with failure reporting, no-replace publication, on-disk sheet identity, mixed-case board suffix refusal, drive-root path splitting, copy handle close propagation, budget boundaries, diagnostics stub alignment and Windows staging-file disposal.
- Corrected round-trip review findings N1-N6: actual PRL/profile spelling on case-insensitive hosts, complete staged inventory and non-sheet byte verification before publish, pinned-handle identity cleanup and POSIX create disposal, close-failure write_failed classification for edits and profiles, fail-closed rename on unsupported POSIX targets and POSIX-only destination separators.
- Corrected round-trip ownership findings R1-R5: pinned destination-parent and staging-root handles for all staged writes, verification and exclusive publication; no-follow staged inventory and source scanning that rejects links, reparse points and nonregular entries; cleanup reporting `cleanup_failed` for missing, renamed or replaced roots and identity-capture uncertainty without deleting unowned replacements; explicit project-file reuse during staged conversion verification; and rendered toolchain profile budget charging including replacement.
- Added the offline prebuilt Circuit JSON importer, bounded shared JSON scanner, normalized physical pin graph, deterministic inspection report and `copperline inspect --circuit-json <file>` CLI operation without KiCad, network or project writes. [Issue #5](https://github.com/Gopalzz-work/copperline/issues/5).
- Added typed engineering requirements validation, the shared bounded JSON scanner, the requirements JSON loader, the read-only `copperline check requirements` command with deterministic machine reports, question and resolution traceability, fixture oracles and the installed CTest case. [Issue #6](https://github.com/Gopalzz-work/copperline/issues/6).
- Corrected output to a POSIX pipe without a reader for all commands: they return exit 1 instead of ending by SIGPIPE, and `kicad-cli` keeps the signal disposition of the caller. Requirement evaluation with invalid arguments now replaces an earlier result with `NOT CHECKED`.
- Corrected the requirements check. Evidence for an undeclared operating case and stored resolutions that contradict the requirements are refused. Rejected documents list each issue by requirement ID and index, and missing information is separate from invalid input. The `mandatory` field is now required.
- Corrected the requirements check for omitted members. Each omitted required member of a requirement, a stored resolution or the document is reported as missing information with its ID and index, and not as `invalid_value`, `invalid_requirement`, `invalid_resolution` or `invalid_schema`. The error category now includes issues after the first 32. The documentation gives the exact conversion for storing a reported resolution.
- Corrected omission masks in the typed C API. Each set bit now fails validation, a bit that does not apply gives `invalid_omission`, and a bit hides only the check that it explains. A case without an operating point is no longer treated as `nominal` in questions and resolutions. A stored resolution with one omitted bound and one wrong bound is now `invalid_resolution`.
- Added the read-only, offline `copperline check part` command. It compares a versioned part record with the installed KiCad symbol and footprint libraries, and it separates a verified match, a confirmed miss, unresolved evidence and an unavailable installation. A result has a hash-bound part binding that a later check rejects as stale after a change. The command has exit status 3 for a result that is not a match. [Issue #8](https://github.com/Gopalzz-work/copperline/issues/8).

### Changed

- Replaced the original Rust plan with a portable C11 engine design. Retained the earlier [specification](docs/history/2026-12-16-spec.md) and [architecture](docs/history/2026-12-16-architecture.md) for reference.
- Specified official KiCad symbol lookup before project-local generation. Defined a copy-only upgrade workflow and human approval rules. These are requirements, not released features.
