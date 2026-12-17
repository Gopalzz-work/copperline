# Disposable schematic trial

**Verdict: the narrow import and editing experiment passed. The TSX decision is open.** The tested input was synthetic, not an export from tscircuit. This drawing contains abstract modules and no verified physical parts. Do not fabricate it.

## Run the offline trial

From the repository root in Git Bash, use CMake, Ninja, GCC, the libjq development files, Bun and KiCad 10. The local UCRT64 installation supplied libjq 1.8.2. Use a new output directory each time.

```sh
cmake -S prototype -B prototype/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc
cmake --build prototype/build
ctest --test-dir prototype/build --output-on-failure
export KICAD_CLI='C:/Program Files/KiCad/10.0/bin/kicad-cli.exe'
bun prototype/trial.mjs prototype/build/importer.exe prototype/build/demo
```

Open `prototype/build/demo/panel.pdf` to review the drawing. Open `panel.kicad_pro` in that directory to edit it. Keep `Trial.kicad_sym` and `sym-lib-table` with the schematic. The `edit/` subdirectory contains the separate change experiment. The trial refuses to overwrite an existing directory.

## What ran

- `panel.mjs` describes the pin order and produces a synthetic subset of [Circuit JSON](https://github.com/tscircuit/circuit-json). `importer.c` reads it from standard input with libjq and emits a pin-to-net list. The test oracle in `verify.mjs` is independent of the panel generator.
- `sheet.mjs` uses a fixed layout and a local symbol library. This Bun adapter, not the C code, writes native symbols, wires, labels and junctions. Component values come from the panel description, not from the importer. Unexpected connections on a fixed wire cause an error.
- KiCad 10.0.8 exported the expected 34 pins on 11 nets. ERC reported zero violations before and after the change. The initial version had two dangling stubs and an undeclared external supply. The revised drawing terminates both stubs at labels and models J1.1 as the external power source.
- On a copy, KiCad re-saved the file. The trial simulated a human note change and patched only the R2 value from 10k to 12k. It checked all unrelated bytes, rejected a second edit with a stale original value, and checked both resistor values in the exported netlist. This is not a general merge algorithm or a GUI editing test.
- One optimized Windows run measured 83 ms to generate the project and 4.14 s through KiCad netlist, ERC and PDF export. Across 100 fresh importer processes after five warmups, median time was 12.94 ms and p95 was 13.79 ms. These include process startup. They do not measure a warm session, a large project or a speedup.

## Limits and next experiment

Use only trusted examples. The importer accepts one explicit net per numbered pin, unique flat references, ASCII tokens, up to 1 MiB of input, 4,096 records and 512 entries per index. It uses linear lookups. It does not validate the entire schema, hierarchy, duplicate JSON keys or real packages. libjq can allocate dynamically. The trial does not establish bounded allocation, library suitability, simulator coverage or safety compliance.

The [tscircuit builder](https://github.com/tscircuit/docs/blob/main/docs/guides/running-tscircuit/programmatically-building-circuits.md) is not installed here. `panel.tsx.example` only passed a syntax build with external dependencies. To try the real builder, review the template and install the dependencies yourself. Run only this trusted example in an isolated environment without credentials. Keep the resulting dependency versions for review.

```sh
bun add --cwd prototype --exact tscircuit react
cp prototype/panel.tsx.example prototype/build/panel.tsx
cp prototype/panel.mjs prototype/build/panel.mjs
bun --no-install prototype/build/panel.tsx
bun prototype/trial.mjs prototype/build/importer.exe prototype/build/real prototype/build/from-tsx.json
```

The last command takes the external file explicitly. It must not substitute synthetic data on failure. Inspect any unsupported record, selector or pin difference before changing the importer. Repeat with hierarchy and a multi-unit symbol before adopting TSX.
