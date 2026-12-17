> Superseded draft. For the current design, see the [active document](../architecture.md).

# Copperline architecture

One Rust program sits between the AI agent and KiCad. It writes the schematic and board files itself, and KiCad's own `kicad-cli` judges every result. No Python anywhere.

Drawn from the [Copperline spec](https://claude.ai/artifact/UZJr47UHc2B9dB3foVCLCJ) as of 16 Dec 2026.

Solid boxes run today. Dashed boxes are optional or come later: KiCad 11's headless API server replaces some `kicad-cli` calls, and the tscircuit layout helper (matchpack and the trace solver, compiled to one executable) can be ported to Rust one solver at a time.

## From intent to fab package

Each step is one change through the safety rails. KiCad, not Copperline, has the last word on every check.

1. **Intent** The agent writes `design.cl`: blocks, parts, nets, rules, fixed panel positions. Copperline resolves every part against the libraries, pin to pad. Judge: `cl-lang` and the libraries
2. **Schematic** `cl-sch` places symbols and draws wires and labels, using the tscircuit helper, then writes the `.kicad_sch` sheets. Judge: `kicad-cli sch erc`, plus the readability score
3. **Netlist cross-check** KiCad's exported netlist must equal Copperline's own, which catches any file-writing bug at once. Judge: `kicad-cli sch export netlist`
4. **Board** Outline, panel parts locked at their coordinates, the rest placed by block, net classes set. Judge: `kicad-cli pcb drc`
5. **Routing** The board goes to FreeRouting as Specctra DSN and comes back as SES. KiCad 10: Copperline writes DSN and reads SES itself. KiCad 11: the API server does both.
6. **Checks** Zones refilled, DRC run, violations grouped into a short summary. Judge: `kicad-cli pcb drc --refill-zones`
7. **Fab release** Gates, exports, output checks and a manifest in a staging folder, published only when every step passes. Judge: zero ERC and DRC errors, no unrouted nets, required BOM fields

## What happens to one change

Checkpoint *→* Apply on a working copy *→* KiCad checks *→* Acceptance rules *→* Fence diff *→* Save

If a check, a rule or the fence fails, nothing is written and the answer says why, with exit code 3 for a failed check or rule and 4 for a fence breach. If `kicad-cli` or FreeRouting crashes or times out, Copperline restores the last checkpoint by itself.

The fence compares the design with the checkpoint by object UUID: moved or rotated parts, swapped footprints, pads that moved under tracks, tracks, vias, nets and zones. Anything outside what the change declared rolls it back.

## What is outside, and why

1. **`kicad-cli`, then the API server** KiCad's own ERC, DRC, zone fill and exports, called as a separate program. Stripping KiCad isn't worth it, since its GUI code is mixed into the parts you'd keep. Pinned to one KiCad version
2. **FreeRouting** The bulk of routing. Its native builds need no Java. GPL-3.0, called as a program
3. **tscircuit layout helper** Two MIT solvers for symbol placement and wiring, wrapped first, ported to Rust later. MIT, pinned versions

Copperline is planned as open source under GPL-3.0-or-later. Full details, sources and open questions are in the [spec](https://claude.ai/artifact/UZJr47UHc2B9dB3foVCLCJ).