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
- Added a lossless reader for KiCad 10 board files to `copperline inspect` and `copperline roundtrip`, with byte-exact copies and one track-width edit. The board format is data in `profiles/kicad-10-board.json`, so another KiCad board format is a new data file. It can be read-only until its edits are tested. [Issue #53](https://github.com/Gopalzz-work/copperline/issues/53).
- Added questions about a KiCad board to `copperline inspect`: a part, a pad, a net, a layer, an object by UUID, and lists in pages. An index in memory gives the answers. [Issue #54](https://github.com/Gopalzz-work/copperline/issues/54).

### Changed

- Replaced the original Rust plan with a portable C11 engine design. Retained the earlier [specification](docs/history/2026-12-16-spec.md) and [architecture](docs/history/2026-12-16-architecture.md) for reference.
- Specified official KiCad symbol lookup before project-local generation. Defined a copy-only upgrade workflow and human approval rules. These are requirements, not released features.
