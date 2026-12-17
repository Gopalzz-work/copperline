# Local reference guide

Use this order for evidence. Do not fetch a missing dependency, rule or manual.

1. Read the project requirements, pinned versions, test cases, build presets and toolchain files.
2. Check the actual compile command. Match the language standard, target, options, include order and preprocessor definitions.
3. Inspect installed declarations, source, examples, release notes and offline manuals for that version. A declaration alone cannot establish ownership, thread safety or timing.
4. Use a small local compile probe or a host test to resolve a specific question. Keep generated files outside the source tree. Do not run target binaries on the host.
5. Cite the local file and line, command output or test. If evidence is missing, state the missing version or file. Ask for a local copy when it blocks the work.

## Tool and board inventory

| Question | Local evidence |
| --- | --- |
| Which analyzer checks exist? | `clang-tidy --version`, then `clang-tidy --config-file="$profile" --list-checks`. Use `--dump-config` to inspect options. |
| Which flags did the compiler see? | Build log, verbose build output and the matching entry in `compile_commands.json`. Compare the compiler target with the intended ABI. |
| Which packages can the sketch use? | `arduino-cli core list`, `arduino-cli lib list`, project lock files and the sketchbook. Use the installed CLI path from [checks.md](checks.md). |
| Which board options apply? | Read the installed core's `boards.txt`, `platform.txt`, variant headers and build output. Match the exact FQBN. |
| Where are the cores? | Check configured data paths first. Typical roots are `%LOCALAPPDATA%/Arduino15/packages`, `~/.arduino15/packages` and `~/Library/Arduino15/packages`. |
| Which CERT item applies? | Read the [local index](../secure-c/references/index.md). Open the matching file, for example [INT30-C](../secure-c/references/cert/INT30-C.md). Use [patterns](../secure-c/references/patterns.md) for examples, not permission to relax the ten rules. |

## Review examples

**C and C++ data boundaries**

- A packet declares an offset and length. First reject an offset greater than the available size. Then reject a length greater than the remaining size. Only then form a pointer. Test zero, exact fit, truncation and the largest representable length.
- On a board with 16-bit `int`, two byte operands can promote to signed `int`. Their product can overflow before assignment to a wider result. Establish the operand ranges. Widen before multiplication. Test the maximum on the target.
- Check every narrowing conversion against both destination limits. A cast can silence a warning without preserving the value. Decode bytes with explicit widths and byte order.

**Desktop C++**

- A view into a temporary string can dangle at the end of the statement. A returned span does not own its array. Keep the owner alive and stable for the entire borrow. Test container growth, replacement and moves.
- For each file, lock and device handle, identify the owner, invalid value and release operation. Use a scope-bound owner. Check final writes and close errors explicitly when data integrity depends on them. Keep destructors nonthrowing.
- A queued callback can outlive a captured reference. Define who cancels the callback and who waits for completion. Exercise shutdown during pending I/O. Check that no worker uses a destroyed owner.
- An atomic flag alone does not protect a multi-field update. Identify the operation that publishes the data. Document synchronization and lock order. A clean TSan run covers only executed interleavings.

**Arduino**

- For an unsigned 32-bit tick counter, compare the unsigned elapsed difference with the interval. At start `0xFFFFFFF0` and now `0x00000010`, the difference is 32 ticks. Test thresholds 31, 32 and 33. Document intentional modular arithmetic. Detect missed service intervals before one full wrap becomes possible.
- Bound the bytes processed per invocation. When a queue fills, define whether to reject, defer or drop input. Test a continuous stream, a partial frame and recovery after overflow.
- On an 8-bit MCU, a multi-byte interrupt counter can tear. Take a consistent snapshot using the core's supported mechanism. Restore the previous interrupt state. Process the snapshot outside the critical section.
- Compute RAM headroom from static data, worst-case stack, interrupt nesting, buffers and any initialization heap. Avoid double counting static buffers. Compare peak measured use and timing with the board budget.

## Evidence for a strict review

For each applicable requirement, record:

```text
Target and scope | rule or property | evidence (file:line, tool/version or test)
Result | uncovered cases | corrective action or approved deviation reference
```

Example: A retry loop stops after 4 calls. Inspect the loop and its callees for hidden waits. Force four timeouts. Check the call count, final error and safe state. A bound on retries does not prove a bound on elapsed time.

For MISRA, use the project's licensed local text and analyzer mapping. Check language coverage, rule classification and manual obligations. Without that material, report the engineering risk without a rule number. Keep the result **MISRA-informed**, not a compliance claim.
