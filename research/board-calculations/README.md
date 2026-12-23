# Separate calculations for the board calculators (T12, #64)

These programs are independent of the C code in `engine/src/calc_*`. They gave the reference values in `engine/tests/test_calc_*.c` and in `docs/board-calculations.md`. They are research programs, not a part of the engine: no build uses them, and they need Python 3 with numpy and scipy. Keep them out of `integration/phase-2`, because the engine has no Python.

Run them again after a change of a model. Run each Python program in its own directory.

## Check the C code

| Program | Use |
| --- | --- |
| `tests.sh` | Builds and runs the seven calculator tests without CMake. |
| `tests.sh memory` | The same with MemorySanitizer (clang). It finds the use of memory that nobody wrote. ASan and UBSan do not find that. Run it after each change of `calc_field*.c`. |
| `tests.sh address` | The same with ASan and UBSan. |
| `mut2.py`, `mut5.py` | Change the C code in one place at a time. A test must find each change: the output says `killed`. `NOTFOUND` means that the source changed, so correct the entry. |
| `build.sh sweep2.c <program>`, then `<program> <seed> <count> [wide]` | Random cross sections: no refusal, and the largest error of the grid. |
| `build.sh probe.c <program>`, then `<program> b <seed> <count>` | Error of the estimated lowest frequency. The first number of each line is in %. |
| The same program, `<program> m <seed> <count> <copper in µm>` | Step of the impedance where solder mask fills a gap, in %. |

## Reference values

| Program | Calculation |
| --- | --- |
| `bem.py`, `cases.py`, `gmask.py`, `pmask.py`, `pmask2.py` | Static impedance with boundary elements, without a grid. With ground copper, and with solder mask in a full and in an open gap. |
| `stat.py` with `fw.py` | A second static solution, with finite volumes, for a pair with solder mask |
| `eddy.py`, `eddy2.py`, `eddy3.py`, `eddy4.py` | Skin effect from the eddy currents in the copper |
| `sda.py`, `sdaw.py`, `last.py`, `last2.py` | Full field in layers (spectral domain): dispersion of a trace and of a pair |
| `sda_opt2.py`, `sda_opt4.py` | Search for the largest dispersion: `python3 sda_opt4.py <kinds> <contrast> [wall in m]`. A kind is one or more letters: `s` single trace, `p` pair, `e` common signal of a pair, `m` solder mask, `i` inner trace. For example `python3 sda_opt4.py sm,pi 3`. One search needs some minutes. |
| `ground-copper/` | Full field with ground copper and vias at a distance: `python3 cp4.py` |
| `wide-pair-gap/` | Full field for a pair with a wide gap between two planes (`pr.py`, `srch.py`) and for ground copper with near vias (`cpw.py`, `srch2.py`) |
| `ret.py`, `ret2.py` | Return current in one and in two planes with resistance |
| `via.py`, `via4.py`, `via5.py`, `via7.py` | Capacitance of a via in cylinder coordinates, 1 to 20 planes |

`stub.c` replaces one platform function, so that the calculators link without the engine.
