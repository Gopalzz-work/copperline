# Changelog

## Unreleased

### Added

- Defined the two-phase C11 design, the domain glossary and the Phase 1 acceptance tests. [Issue #1](https://github.com/Gopalzz-work/copperline/issues/1) tracks the work.
- Added three experimental C11 programs for pin connectivity, overview ordering and component spacing. Bun adapters generate and check editable KiCad schematic copies.
- Added a repeated-channel TSX fixture with a multi-unit IC, separate layout trials and a disposable KiCad compatibility probe.
- Added the Safety-critical clang-tidy policy and five local CTest checks. These checks do not establish safety compliance.
- Selected functional-only local verification. Added separate GitHub-hosted checks for the prototype.
- Added `/implement-spec` with a Copperline implementer and a separate read-only reviewer.

### Changed

- Replaced the original Rust plan with a portable C11 engine design. Retained the earlier [specification](docs/history/2026-12-16-spec.md) and [architecture](docs/history/2026-12-16-architecture.md) for reference.
- Specified official KiCad symbol lookup before project-local generation. Defined a copy-only upgrade workflow and human approval rules. These are requirements, not released features.

### Fixed

- Corrected two dangling wire ends and the external supply declaration in the synthetic panel fixture. The reference projects were not repaired or modified.
