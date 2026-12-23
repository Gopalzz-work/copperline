# Registration of board parts

## Added

- Each board ticket registers its sources, tests, fuzz modes, commands and hosted scripts in one file in `engine/parts`. The build and all checks read these files. A file that no list registers stops the build. [Issue #53](https://github.com/Gopalzz-work/copperline/issues/53).
- Parts can share a command, such as `inspect`, if each of them states which arguments it accepts.
- Each registered test starts with an empty work directory that no other test uses.
- `engine/coverage/<part>.json` has the coverage thresholds of a part.
- All programs link the math library on Linux and macOS.

## Changed

- `c-cpp local` leaves out the board tests, because it stops at 300 seconds. Its build log says `NOT RUN` with their number. `verify.sh` runs them as a separate mandatory step.

See [Board parts](../agents/board-parts.md) for the file format.
