# Board current and heat

## Added

- Added calculators for the voltage drop, the current density and the temperature of a given copper shape, with several layers and plated holes. Each voltage and each temperature of a part has a range that contains the exact solution of the model. With the heat of a current, the ranges are estimates. The tests reproduce published examples. The highest current density is always `NOT CHECKED`, because its range has no complete proof. The result has a value and a place that only show where to look first. No command uses them yet. [Issue #70](https://github.com/Gopalzz-work/copperline/issues/70).

## Documents

| Question | Read |
| --- | --- |
| Which models are there, and what is their error? | [Board current and heat](../calc-current-heat.md) |
| Which published examples and measured boards were compared? | [Published examples](../calc-current-heat.md#published-examples) and [measured boards](../calc-current-heat.md#comparison-with-measured-boards) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/calc_current.md) |

## Manual C review

| Rule | Result |
| --- | --- |
| Simple control flow, no recursion | No `goto`, `setjmp` or recursion. The trees of squares and joints use loops with a parent index. |
| Fixed loop limits | Each loop has a limit from an array size or a constant: 64 rounds, 400 steps of the network solver, 2^20 moves in one cycle, 131072 squares. The end of a limit gives `NOT CHECKED`. |
| No allocation | The caller supplies `CpSheetWork`, about 150 MB. On the stack, the largest object is a drawing of 32 x 32 distances, about 8 kB. |
| Short functions | At most 60 lines and 3 levels, checked by clang-tidy. |
| Checks of inputs and results | The functions in `calc_copper.h` and `calc_heat.h` check null pointers, counts, layers, finite numbers and coordinates before they use them. The functions in the other headers get data that `cp_sheet_solve` checked. The range is calculated in two ways and compared. |
| Small scope, no hidden state | No static data that changes. Two calls with the same input give the same result. |
| Preprocessor and pointers | Constants only, no function pointers. |
| Warnings | GCC and Clang with `-Wconversion -Wsign-conversion -Werror`, clang-tidy and Cppcheck have no findings. |
| CERT INT30-C, INT32-C, FLP34-C | Coordinates are added in 64 bits. A `double` becomes an integer only after a limit check. |
| CERT FLP30-C, FLP32-C | No loop counts with a floating-point number. The arguments of `sqrt`, `log2` and `pow` are not negative. |

Exceptions: `// NOLINT(bugprone-easily-swappable-parameters)` marks functions with two parameters of the same type, for example a square and a side. Links of the network have `float` conductances to save memory. Parallel links and the sum of the links of each node are added as `double`, and the sum uses the rounded links, so the network has no false link to the ground. The rounding of one link is at most 6e-8 of its value. The margin of the range is 1e-6 of the power.

Tool results do not establish compliance with a standard.
