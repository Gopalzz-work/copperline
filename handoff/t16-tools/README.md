# Test tools for the router job (T16, #68)

These are working scripts from a cloud container, not maintained code. Their paths start with `/tmp`: change them first.

- `scripts/`: `reg.sh` runs the tests of the part, `chk.sh` the coverage gate and the static analysis, `cv.sh` the coverage of the router files only, `tb.sh`, `tr.sh`, `build.sh` and `runtests.sh` the unit tests with sanitizers, `tc.sh N` changed inputs. `fr-real.sh` starts the Java build of Freerouting 2.6.0. `P.java` and `H.java` add a message to a class of Freerouting, `W.java` stops it at a place.
- `compare/`: `geo2.py SEED N` compares clearances with KiCad, `conn2.py SEED N` missing connections, `e2e.py SEED N` routes random boards and runs the KiCad rules check. `b.sh` builds `dump` and `route` for them.
- `demo/`: `r6.sh` routes the 13 KiCad demonstration boards with and without their old tracks. `round6d.txt` (with) and `round6s.txt` (without) are the results at 48141c9b.
- `review4/`: the boards of the fourth review. `e1.py` and `e1b.py` distance between holes, `e3b.py` tuning profile, `e7.py` unused copper, `e4b.py N` and `e4c.py N POINTS` time, `e5b.py` large coordinates, `th.py SEED N` random boards with many holes. `mk5.sh` builds their `tool`.
