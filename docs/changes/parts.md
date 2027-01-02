# Registration of board parts

## Added

- Each board ticket registers its sources, tests, fuzz modes, commands and hosted scripts in one file in `engine/parts`. The build and all checks read these files. A file that no list registers stops the build, and so does text that CMake could join or split. [Issue #53](https://github.com/Gopalzz-work/copperline/issues/53).
- Parts can share a command, such as `inspect`, if each of them states which arguments it accepts.
- Each registered test starts with an empty work directory that no other test uses.
- `engine/coverage/<part>.json` has the coverage thresholds of a part.
- The usage error of `main.c` also names each new command of a part, in the short form of the other commands.
- All programs link the math library on Linux and macOS.

## Changed

- `c-cpp local` builds and tests the first release only, because it reads at most 512 compile entries and stops at 300 seconds. Its build log says `NOT BUILT and NOT TESTED` with the numbers of the parts. `verify.sh production` builds and tests them in its complete run, and `parts.sh check` requires each source and each case.
- A real KiCad case of a part runs with other tests. It uses the places of two tests, so that KiCad has a processor.
- A test file of the first release can have a name from a variable if its case is mandatory.

## Manual C review

This review is for the hooks in `engine/src/main.c` and the generated header `copperline_parts_commands.h`. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Function pointers (rule 9) | None. The build writes one small function for each command. It compares the command name, calls the `ACCEPTS` function of the part and then its handler, all by name. The fuzz program has a table with function pointers, but it is test code. |
| Control flow and size | No loop or recursion for the commands. Each command has one function, which calls the next one if it does not accept the arguments. The depth of the calls is the number of commands, and no function grows with it. |
| Fixed bounds | The number of commands is known at build time. The loop for the help lines stops at the size of the constant array. |
| Generated text | The loader accepts only function names that start with `cp_`, and command and usage text without quotation marks or backslashes. |
| Usage error | The text is constant. `_Static_assert` stops the build if it does not fit into `CP_RECOVERY_CAP`. An error structure has the size of the first release. |
| Stack | The parts do not make a path of the first release longer. `stack-use.sh` measures all functions and paths, also those of the parts, and has no exception. |
| Errors | A failed write of the help text gives exit `1`. The handler checks its arguments and its writes, and its result is the exit code. |
| Evidence | `unit_parts_data`, `unit_parts_errors`, `installed_parts_build`, and `engine-static.sh`, which also checks the generated header. |

## Documents

| Question | Read |
| --- | --- |
| How do I register a part? | [Board parts](../agents/board-parts.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/parts.md) |
