# Circuit JSON fixtures

These synthetic, redistributable fixtures exercise the offline Circuit JSON subset in `docs/circuit-json.md`.

- `dual-follower.json`: two repeated divider instances with local references `R1` and `R2`, one multi-unit `U1` (`unit_count` 3) with an explicit `copperline_unit_mapping`, ignored `source_board`, `pcb_component` and `schematic_port` records, and ignored non-electrical fields.
- `dual-follower-reordered.json`: the same records in reversed and reordered sequence, including reversed field order in some records.
- `dual-follower-right-r2-pin1.json`: the same records as the base fixture with only `t_right_r2_1` moved from `n_bias_b` to `n_bias_a`.

`motor-control.json` is the circuit of the [overview example](../../docs/schematic-overview.md): a supply, a controller, a guard interlock, a motor driver, a motor and a current sense amplifier. The parts are synthetic. Its nets are written by hand in `engine/tests/case_schematic_real_overview.cmake`.

The independent expected graph is hard-coded in `engine/tests/test_circuit_json.c`. No generator derives the oracle from the importer. The base fixture has five components, sixteen pins, six nets and sixteen connected pins:

- `BIAS_A`: `c_u1` pin 3, `c_left_r1` pin 2, `c_left_r2` pin 1
- `BIAS_B`: `c_u1` pin 5, `c_right_r1` pin 2, `c_right_r2` pin 1
- `GND`: `c_u1` pin 4, `c_left_r2` pin 2, `c_right_r2` pin 2
- `OUT_A`: `c_u1` pin 1, `c_u1` pin 2
- `OUT_B`: `c_u1` pin 6, `c_u1` pin 7
- `V5`: `c_u1` pin 8, `c_left_r1` pin 1, `c_right_r1` pin 1

The changed fixture differs at only `/RIGHT` `c_right_r2` pin 1 (`BIAS_B` to `BIAS_A`).

The installed CLI test `engine/tests/case_circuit_json.cmake` runs `copperline inspect --circuit-json <file>` against private copies of these fixtures for the graph oracle, reordering, changed pin, multi-unit, invalid input, limits, byte preservation, deterministic output and error exits.
