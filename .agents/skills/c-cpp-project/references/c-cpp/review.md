# Safety and platform review

Apply the ten rules strictly to firmware, real-time work and safety functions. Record the reason, risk and test for any desktop exception.

## Apply the Power of Ten

Use Gerard J. Holzmann's *The Power of Ten: Rules for Developing Safety-Critical Code* (NASA/JPL, 2006, DOI 10.1109/MC.2006.212). These are engineering checks, not NASA certification. The original targets C. Apply the same properties to C++.

1. **Control flow.** Use structured branches and early returns. Exclude `goto`, `setjmp`, `longjmp` and direct or indirect recursion. Check the call graph across modules. In critical C++, use explicit error returns instead of exceptions.
2. **Termination.** Give each loop a statically provable maximum. Bound retries and input scans. Return a defined error on exhaustion. A timeout alone does not bound the iteration count. Only a perpetual scheduler may run forever. Bound each dispatch, including each Arduino `loop()` call.
3. **Memory.** After initialization, use fixed capacity. Check hidden allocations in container growth, strings, callbacks and logging. Define the full-buffer response. Budget stack depth, interrupt nesting and static storage. Avoid VLAs and `alloca`.
4. **Function size.** Keep one purpose per function. Use one declaration or statement per line. Review functions longer than about 60 lines for separation by responsibility.
5. **Assertions.** Average at least two meaningful, side-effect-free Boolean assertions per function across the critical scope. Check invariants and preconditions or postconditions. Report the count and scope in strict audits. Reject constant or redundant tests. Define recovery or a safe state on failure. Keep input validation and recovery active with `NDEBUG`. A debugging `assert` alone does not provide recovery.
6. **Scope.** Initialize data in the smallest scope. Give each value one purpose. Prefer local state, private linkage and explicit owners over shared mutable globals.
7. **Contracts.** Check parameters inside each function. Check each non-void result, including partial I/O and cleanup failures. Only discard a result explicitly when success and failure require the same action. Explain why.
8. **Preprocessor.** Prefer typed constants and inline functions. Limit macros to simple, complete syntax. Exclude token pasting, variadic and recursive macros. Isolate and justify conditional compilation beyond include guards. Test each supported variant.
9. **Indirection.** Limit dereferencing to one level. Do not hide it in macros or typedefs. Exclude function pointers. Review callbacks, virtual dispatch and overloaded operators for hidden call paths. If an SDK requires callbacks, isolate them and report the exception. Check their targets and lifetimes.
10. **Diagnostics.** Use the strongest applicable compiler warnings from the first build. Require zero warnings in project code. Run static analysis on changes and daily during active development. Prefer a second independent analyzer. Do not suppress a defect to pass a check. Report any missing coverage. Do not schedule jobs without permission.

## Apply MISRA by language

Use the project's edition, amendments, classification and licensed rule text. Otherwise use MISRA C:2025 or MISRA C++:2023 as guidance. Check the dialect first. MISRA C++:2023 targets C++17, not every Arduino dialect.

- Review integer promotions, signedness, narrowing, shift widths and overflow **before** arithmetic. Check ranges before casts. Check object lifetime, alignment, aliasing, pointer bounds, sequencing, initialization and every error path. Use explicit Boolean conditions and handle unexpected enum values.
- For formal work, use the local MISRA Compliance:2020 process documents. Map applicable rules and directives to tool or manual evidence. Include external code and uncovered configurations. Mandatory rules permit no deviation. Required deviations need a documented justification and formal approval. Apply the project policy to advisory findings. Never grant approval yourself.
- Without authoritative text and coverage evidence, say **MISRA-informed review only**. Do not invent IDs, infer compliance from CERT checks or treat a clean tool run as proof.

## Design for the actual platform

**Desktop and shared logic**

- Keep OS and device calls behind small adapters. Test pure logic with fake clocks and I/O. Define width and byte order at data boundaries. Decode fields instead of casting buffers to structs.
- In C++, prefer value types, RAII and the rule of zero. Document ownership and the lifetime of borrowed views. Check invalidation after moves or container changes. Use fixed storage on critical paths. For ordinary desktop ownership, prefer a unique owner over raw `new` and `delete`.
- Define lock order, shared state, cancellation and shutdown. Join workers before their data expires. Do not call unknown code under a lock. Test races, timeouts and shutdown with work pending.

**Arduino and embedded targets**

- Check the fully qualified board name (FQBN), board options, core and libraries. Ask for the board if it changes the answer and the project does not specify it. Do not assume AVR, a 32-bit `int`, full STL support, exceptions or RTTI.
- Keep `setup()` and `loop()` thin. Put reusable logic in `.c` or `.cpp` files. Use bounded state machines instead of blocking waits. Test unsigned elapsed-time subtraction across timer rollover. Check the maximum interval between samples.
- Keep interrupt handlers short. Defer I/O, allocation and blocking work. `volatile` does not provide atomicity or synchronization. Use board-supported atomic operations or short critical sections that restore the previous interrupt state.
- Check flash, SRAM, worst-case stack and timing against board limits. Test overflow, a full queue, a missing device and stalled input. Host tests cannot establish interrupt latency, electrical behavior or watchdog safety.
