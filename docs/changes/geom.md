# Copper geometry

## Added

- Added measurements of the real copper of a board: distance, area, openings under a track, the shortest path and the narrowest place between two pads. The filled zones, tracks, pads and vias of a net count as one area. No command uses the measurements yet. [Issue #58](https://github.com/Gopalzz-work/copperline/issues/58).

## Documents

| Question | Read |
| --- | --- |
| What can it measure, and how do I use it? | [Copper geometry](../copper-geometry.md) |
| How large can an error be? | The comment at the start of `engine/src/geom.h` |
| How fast is it? | [Speed](../copper-geometry.md#speed) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/geom.md) |

## Manual C review

This review is for `geom_*.c` and their headers. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Memory | The caller owns all arrays. Each function checks a capacity before it writes, and returns `CP_GEOM_FULL` when an array is too small. No function allocates, and there is no static data that can change. The largest function has 8.7 KB on the stack. |
| Recursion and loops | No function calls itself, and there are no function pointers. Each loop has a limit from the number of triangles, points or steps. A search that uses its limit returns `CP_GEOM_LIMIT`, which is never a pass. |
| Integer safety | Coordinates are at most 1 m, and each point is checked before use. So a difference fits in 32 bits, a product of two differences in 63 bits, and the sign of a cross product is exact. Areas use `int64_t`: 4 m² are 4 × 10^18 nm². |
| Floating point | `double` gives lengths, widths and the points of curves. A value is checked for its range before a conversion to an integer. No decision about left, right, inside or outside uses it. Divisors are checked for 0. |
| Joined multiply and add | The results of 80,000 random necks are equal with and without FMA instructions. |
| Indices | A triangle, vertex or link number that is -1 has a meaning, and each use checks it. An index from the caller is compared with its count. |
| Old results | A net has the stamp of its meshes. When a mesh was built again, or another net uses it, a search returns `CP_GEOM_NOT_READY`. |
| Time | The time to join copper grows a little faster than the number of corners. A net with 70,000 corners on one layer needs 0.3 s. |
| Exceptions | None. No line has a suppression for a tool. |
| Evidence | The `unit_geom` cases, ASan and UBSan runs, clang-tidy and Cppcheck. [Evidence](../copper-geometry.md#evidence) has the comparisons with KiCad. |
