# Extra checks for trusted projects

These checks are optional. Each block that you add to `.c-cpp.json` makes the corresponding check mandatory in `verify`. To run one check, use its command. Do not enable a check that does not apply.

For a real example, use the button lab in the source ZIP. It checks when a simulated button becomes active. From the source folder, try `c-cpp mutate --project examples/lab`. No device is necessary.

```json
{
  "memory": "button",
  "profile": { "binary": "button", "expect": "off,on,on", "maxMs": 2000 },
  "simulate": { "binary": "button", "expect": "off,on,on", "maxMs": 2000, "maxFrame": 1024 },
  "mutation": { "baseline": "button", "mutant": "mutant" },
  "proof": { "source": "proof.c", "engine": "cbmc", "unwind": 8 }
}
```

Use paths relative to the fresh build for binaries. Windows also tries the .exe suffix. The proof source and seed folder are relative to the project. These commands execute trusted programs. Test programs must not control hardware or change project files.

## Memory

`c-cpp memory` runs the specified host test executable with Valgrind Memcheck. Use a normal build without sanitizers. Install Valgrind and matching C library debug symbols on Linux. The selected process must exit successfully, report zero errors and free all heap blocks. This is stricter than checking definite leaks alone. It does not inspect every child or every test in CTest. Keep separate sanitizer and ownership checks.

## Time and stack

`c-cpp profile` requests a Release build. It starts the selected program with no arguments. Require exactly one printable output line that matches `expect`. Use ASCII without double quotes. Keep the line below 1024 bytes. The result includes standard error. Each invocation has a 60-second timeout.

After one warm-up, all nine measured runs must finish within `maxMs` (1 to 60000 milliseconds). The report gives the median and maximum. Numbered files contain the outputs. The sample log starts with warm-up number zero. The clock includes process startup, scheduling, exit checks and reading the log. Use a workload that takes hundreds of milliseconds or more. The Windows clock can have 16 ms resolution. This is not a microbenchmark. For comparisons, see [benchmarks](benchmarks.md).

`c-cpp simulate` runs a host model that you supply. Use GCC with Ninja. Use the default Ninja target name and output directory. For example, the target `button` must build `button` or `button.exe`. At least one reported source must belong to that target. Each project source in the compilation database must have a GCC stack report with static frame sizes. Check excluded files, libraries and custom build steps separately. The command rejects missing reports, dynamic frames and any frame above `maxFrame` (1 to 1048576 bytes). It checks the model output and time as above. This does not measure total stack, interrupt nesting or hardware execution time. Check those on the device.

## Bounded checks

`c-cpp prove` checks one C harness with its own main function. Include the same implementation that the program uses. State assumptions and model inputs explicitly. The command does not import project compiler flags. Check the target widths, preprocessing and library model yourself.

- `cbmc` uses an unwind bound from 1 to 1000 and checks unwinding assertions. The CLI requires a successful JSON verdict, at least one assertion property and success for every reported property. Incomplete checks fail. Success applies to this harness and these bounds only.
- For Frama-C Eva, use `"proof": {"source":"proof.c","engine":"eva"}` without an unwind field. Include an ACSL assertion. The checker sets the Eva state propagation budget to 32. The CLI requires a completed main analysis, zero alarms and a nonempty all-valid assertion summary. Unknown text formats fail. Review assumptions and reachability separately.

## Mutation and fuzzing

`c-cpp mutate` tests two executables that you supply. Build a reference and a version with one intentional behavior change. Each accepts one unsigned decimal argument and prints one deterministic result line. The native checker generates boundary cases: 0, 1, 2, 127, 128, 255, 256 and 65535. It runs each executable twice per case. Both runs must agree and exit successfully. At least one case must distinguish the two implementations. A crash does not count. This checks one supplied mutant, not all possible source mutations.

For `fuzz`, add `"corpus": "tests/seeds"` inside the fuzz settings to reuse a nonempty seed directory. The verifier requires evidence that libFuzzer loaded inputs. It creates a separate new-seeds directory in the run folder for discoveries. Keep input directories free of secrets and links. Save failures as regression tests.
