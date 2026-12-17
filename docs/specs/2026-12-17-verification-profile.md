# Local functional tests and hosted verification

Goal: give Copperline developers a local functional result without requiring sanitizer runtimes or analyzer installations on each PC. Require separate GitHub-hosted evidence for the reviewed revision. Preserve the Safety-critical policy and human review.

1. The shared verifier selects the local pipeline from an explicit project setting. Without it, local means full verification. An explicit full verification never becomes a functional-only run.
2. Copperline opts in at the repository root. The local pipeline builds normally, runs nonempty CTest and reports that hosted evidence is outstanding. On the foundation branch it tests the bundled verifier. Switch to the real engine target when it exists. Invalid configuration, missing targets and failed tests fail locally. The verifier does not contact GitHub.
3. Hosted jobs build and test a separate pinned prototype fixture on Linux, Windows and macOS. Run diagnostics, static analysis, coverage, input stress, performance and KiCad checks on supported hosted targets. Never use a self-hosted runner or project secrets.
4. Separate a successful local run from merge approval. No skipped or failed required job can satisfy the aggregate gate. Production features that do not yet exist, including threaded code and simulation adapters, need their own tests when introduced.

Non-goals: changing the default for other projects, upgrading the user's globally installed tools, disabling explicit checks, uploading private projects or changing remote settings automatically.
