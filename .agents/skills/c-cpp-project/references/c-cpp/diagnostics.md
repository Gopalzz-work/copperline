# What a clean clang-tidy result can miss

Use the row for the reported check. These notes describe this package's fallback, not every project's configuration.

| Check | What it detects | What to do next |
| --- | --- | --- |
| `misc-no-recursion` | A call cycle visible to the analyzer. | Trace the reported cycle. Inspect indirect calls, destructor paths and calls across translation units manually. |
| `readability-function-size` | The fallback sets a 60-line threshold. Line count and statement count differ. | Separate responsibilities. Inspect nested branches and macro expansions even in short functions. |
| `bugprone-assert-side-effect` | Some changes to program state inside recognized assertions. | Review custom macros and function calls manually. Move required work outside the assertion. Exercise both debug and release builds. |
| `bugprone-unused-return-value` | All profiles match all function names. Only Safety-critical rejects explicit casts to void. | Check partial success and cleanup failures. Review deliberate discards and assignment-like operators manually. |

## Examples of evidence

- **Lifetime:** A view survives a container reallocation. Record the operation that invalidates the view and the next access. Test with growth forced.
- **Arithmetic:** A valid byte count on a desktop can exceed a board's addressable range. Record target widths and test the conversion boundary.
- **Time:** Arduino `millis()` returns `unsigned long`. A 32-bit counter wraps after about 49.7 days. Keep matching unsigned widths. Test an interval across rollover rather than waiting for real time to pass.
- **Race:** A repeated TSan test covers only observed thread interleavings. For device interrupts, inspect the actual board synchronization primitive and measured latency.

## Source record

Original summaries. These links identify sources, not runtime dependencies.

- LLVM 21.1.8, `clang-tools-extra/docs/clang-tidy/checks/`: `misc/no-recursion.rst`, `readability/function-size.rst`, `bugprone/assert-side-effect.rst`, `bugprone/unused-return-value.rst`. Source: https://github.com/llvm/llvm-project/tree/llvmorg-21.1.8/clang-tools-extra/docs/clang-tidy/checks
- Arduino Language Reference: https://docs.arduino.cc/language-reference/en/functions/time/millis/
