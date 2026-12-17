# Offline test design

Use the relevant row. For tooling and thresholds see [verification](verification.md).

| Risk | Test or measurement |
| --- | --- |
| Bounded state machine | Inject a fake clock. Test each state, transition, timeout and cancellation. Count operations per dispatch. |
| Fixed-capacity queue | Exercise empty, one item, full, overflow, wraparound and recovery. Check ordering and ownership after rejection. |
| Interrupt handoff | Simulate updates between reads. Check for lost events. Measure interrupt latency and nesting on hardware. |
| Stack and memory | Combine map-file totals, maximum call depth and interrupt frames. Compare with target measurements under peak load. |
| Numerical stability | Check zero, extreme magnitudes, cancellation, NaN and infinity. Use physical tolerances and state the units. |
| Floating-point comparison | Handle non-finite inputs first. Choose an absolute tolerance near zero and a relative tolerance at scale. Check both sides of each boundary. |
| ABI and portability | Build with the real target widths and signedness. Test recorded wire bytes on both platforms. |
| C++ ownership | Force each acquisition to fail in turn. Check single release, view validity, shutdown ordering and exception paths. |
| Parser fuzzing | Exercise the same parser as production. Bound allocations and output. Save each failing input as a regression test. |
| Coverage | Investigate untested decisions and failure paths. A high line percentage cannot show all branches or requirements. |

Keep hardware access behind narrow adapters. In CTest, register test executables from the project's existing framework. Do not fetch a test library as part of a check.
