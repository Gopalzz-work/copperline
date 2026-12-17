# Changelog

## Unreleased

### Added

- Defined the two-phase C11 design, the domain glossary and the Phase 1 acceptance tests. [Issue #1](https://github.com/Gopalzz-work/copperline/issues/1) tracks the work.
- Added the Safety-critical policy and functional checks for the bundled C11 verifier.
- Added GitHub-hosted checks with a separate pinned prototype fixture. These checks do not establish safety compliance.
- Added `/implement-spec` with a Copperline implementer and a separate read-only reviewer.

### Changed

- Replaced the original Rust plan with a portable C11 engine design. Retained the earlier [specification](docs/history/2026-12-16-spec.md) and [architecture](docs/history/2026-12-16-architecture.md) for reference.
- Specified official KiCad symbol lookup before project-local generation. Defined a copy-only upgrade workflow and human approval rules. These are requirements, not released features.
