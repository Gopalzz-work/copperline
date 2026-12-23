# Board calculations

## Added

- Added calculators for the impedance of a trace or a pair, the width for a target impedance, the inductance and capacitance of a via, and the share of the return current. Each result has its model, an error range and a valid range. A result outside that range is NOT CHECKED. No command uses the calculators yet. [Issue #64](https://github.com/Gopalzz-work/copperline/issues/64).
- Added the shared result of all physics calculators, `calc.h`. A result passes a limit only if its full error range is inside the limit.

## Manual C review

This review is for `calc.c`, `calc_field.c`, `calc_field_grid.c`, `calc_field_solve.c`, `calc_field_width.c`, `calc_via.c`, `calc_return.c` and their headers. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Fixed upper bounds | A grid has at most 208 lines in one direction. The solver stops after 1,000 steps and the width search after 32. The tests include the largest number of layers and the ends of the valid range. |
| No dynamic allocation | The caller owns the work memory of 3.7 MiB. Its first content has no effect: a test fills it with NaN. No calculator has static storage that can change. |
| Integer safety | Lengths are positive and at most 10 mm before a calculation uses them. The width search refuses a negative width, and a width that does not fit in a coordinate. |
| Floating-point numbers | An input that is not finite is refused. A division is only by a value that is checked before. A result that is not finite is NOT CHECKED. |
| Error of the solver | A solution that stops too early gives a wide range, not an incorrect value, because each step has a permitted field. |
| Exceptions | Four functions have `NOLINT(bugprone-easily-swappable-parameters)`: `cp_calc_finish`, `line_count`, `line_reach` and `add_pair`. The first has the order value, low, high and refuses another order. The others are file-local, and the tests with exact solutions use them. |
| Evidence | The seven `unit_calc` cases, ASan, UBSan and MSan runs, clang-tidy and Cppcheck. |

## Documents

| Question | Read |
| --- | --- |
| Which models are there, and how accurate are they? | [Board calculations](../board-calculations.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/calc.md) |
