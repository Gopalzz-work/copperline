# Integration guardrails

Protect Copperline's main branch with GitHub pull requests, one fresh independent approval and the GitHub Actions check `Copperline required checks`. Do not grant a bypass. A human reviewer remains necessary even if GitHub counts a non-human review.

The coordinator may use an open dependency within Phase 1 only after its reviewed commit is integrated and verified on the same integration branch. GitHub remains authoritative for issue state and relationships. Keep the progress record separate from production code. Reject unknown relationships, stale evidence, unrelated commits, conflicting owners and unsupported scope. The exception is for scheduling only. It grants neither closure nor merge permission.

The [active ruleset](https://github.com/Gopalzz-work/copperline/rules/29801150) targets only main. [Configuration](../agents/main-ruleset.json) records the expected settings. GitHub enforces one approval from someone other than the last pusher and dismisses stale approvals. Confirm that the reviewer is a human with write access. A sole maintainer cannot approve their own PR. Do not enable a bypass.

## Editor scope

[Pi Lens](../../.pi-lens.json) skips the bundled verifier, isolated CI checkout and build output. Check the verifier in its source repository or with its actual CMake configuration. [clangd](../../.clangd) uses `build/checker` for direct inspection of bundled sources and `build/engine` for owned engine sources. Generate the latter with Ninja and `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` once the production target exists. Use separate platform build directories. Do not load a Linux database on Windows. Reload Pi and restart clangd after changing project settings.

Pi Lens 4.5.2 cannot exempt individual C keywords, platform macros or permission literals. Keep owned diagnostics active. If a false positive recurs in owned code, report the specific rule and a minimal example upstream.

## Verification

Follow the [CI regression property rule](../agents/regression-properties.md) for every defect.
Use project-scoped editor settings to separate the bundled verifier from owned C diagnostics. Do not reduce hosted analysis or the Safety-critical policy. [Ticket #2](https://github.com/Gopalzz-work/copperline/issues/2) must introduce installed production CLI tests and required hosted evidence before #3 extends their coverage.
