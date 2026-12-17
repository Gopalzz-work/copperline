# Verification profile implementation plan

[Scope and acceptance criteria](../specs/2026-12-17-verification-profile.md)

1. Shared verifier: add a failing contract in `c-cpp-skills/tests/verify.test.js`. Extend `cli/src/config.c`, `verify.h` and `main.c`. Test opt-in selection, unchanged defaults, failures, malformed settings, explicit full checks and JSON reports. Build with CMake and run CTest and the shared Bun tests.
2. Project selection: update the shared agent guides and the Copperline project preset. Select the bundled verifier as the foundation host until the production target exists. Keep the pinned prototype in an isolated CI checkout. Build the project checker and run its local command on this PC. Require only a normal build and CTest plus an explicit notice that hosted evidence is pending.
3. Hosted checks: add a GitHub Actions workflow for the existing CMake targets and trusted fixtures. Check the workflow with actionlint. Exercise locally testable commands and failure conditions. Record hosted jobs as unverified until GitHub runs them.
4. Align the build instructions, verification ADR and handoff. Keep the QA decision for a local test separate from the merge gate. Do not change branch protection without approval.
