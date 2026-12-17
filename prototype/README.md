# Disposable schematic trial

**Verdict: TSX passed a narrow connectivity trial with an explicit adapter.** The original panel test used synthetic input. The second test uses the installed tscircuit builder, real part numbers and stock KiCad symbols. Neither design is for fabrication.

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

## Real TSX, repeated sheets and a dual op amp

Run the CMake steps above first. Use the locked dependencies in `prototype/` and the standard KiCad 10 symbol and footprint libraries. Start from the repository root with a fresh output path. Run only the trusted fixture, not arbitrary agent-supplied code.

```sh
bun --no-install prototype/dual-trial.mjs prototype/build/importer.exe \
  prototype/build/dual-review 'C:/Program Files/KiCad/10.0/share/kicad' "$KICAD_CLI"
```

Open `dual.pdf` or `dual.kicad_pro` in that output directory. Keep `divider.kicad_sch` with the root schematic. Inspect `source.json` for the original builder output and `mapping.json` for the path-to-reference mapping. The two XML netlists and ERC reports show the results before and after KiCad re-saved the project.

### Evidence and limitations

Tested with Bun 1.4.5, tscircuit 0.0.3366, React 19.3.1 and KiCad 10.0.8. The [builder](https://github.com/tscircuit/docs/blob/main/docs/guides/running-tscircuit/programmatically-building-circuits.md) produced no errors or warnings for `dual.tsx`. Both exported netlists matched the independent oracle: five physical parts, 16 pins and six nets. All three pages passed ERC twice.

- **Part identity.** Four [Yageo RC0603FR-0710KL](https://eb.yageo.com/irj/servlet/prt/portal/prtroot/B2B.HomePage) resistors and one [TI LM2904P](https://www.ti.com/product/LM2904/part-details/LM2904P) retain their MPNs, values and mapped KiCad footprints. The adapter compares pin numbers, pad types, pin-to-pin distances and drill sizes with the installed footprints. It does not prove orientation, pad outlines, tolerance, availability or electrical performance.
- **Hierarchy.** The builder represents both dividers with local R1 and R2 names. The flat C11 importer rejected these duplicate names without the adapter. The adapter maps LEFT to R1/R2 and RIGHT to R3/R4. KiCad uses one shared child file with two instance paths. Editing that file changes both instances. Changing only RIGHT/R2 pin 1 in the input affected only R4.1. The fixed writer correctly refused to short it to the original net.
- **Multiple units.** The TSX input represents U1 as one eight-pin package. The KiCad adapter supplies the mapping for U1A (1–3), U1B (5–7) and U1C (4 and 8). It checks those numbers against the installed LM2904 symbol. The exported netlist contains one U1. This does not prove that TSX represents independent graphical units itself.
- **Negative cases.** The trial reverses record order, mutates one connection and rejects duplicate instance names, an inconsistent resistance, missing pads, altered pad spacing and builder errors.

The original `panel.tsx.example` also ran. Its abstract blocks caused twelve missing-footprint errors. Only the projected connectivity records matched the panel oracle. Do not discard builder errors in a production importer.

**Recommendation:** keep TSX as a candidate authoring format. Preserve instance paths and explicit symbol-unit mappings in Copperline. The trial uses a fixed drawing, named nets and one hierarchy level. Test arbitrary connections, deeper hierarchies and human edits before adopting a general importer.
