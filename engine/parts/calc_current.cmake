# Voltage drop, current density and temperature of a board (#70).
copperline_part(calc_current
  SOURCES
    engine/src/calc_copper.c
    engine/src/calc_copper_flow.c
    engine/src/calc_copper_join.c
    engine/src/calc_copper_local.c
    engine/src/calc_copper_mesh.c
    engine/src/calc_copper_net.c
    engine/src/calc_copper_peak.c
    engine/src/calc_copper_shape.c
    engine/src/calc_copper_sheet.c
    engine/src/calc_copper_thin.c
    engine/src/calc_copper_tree.c
    engine/src/calc_heat.c

  PROGRAM copperline-calc-copper-tests
    FILES
      engine/tests/test_calc_copper.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-bridges-tests
    FILES
      engine/tests/test_calc_copper_bridges.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-chains-tests
    FILES
      engine/tests/test_calc_copper_chains.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-density-tests
    FILES
      engine/tests/test_calc_copper_density.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-gaps-tests
    FILES
      engine/tests/test_calc_copper_gaps.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-ladders-tests
    FILES
      engine/tests/test_calc_copper_ladders.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-layout-tests
    FILES
      engine/tests/test_calc_copper_layout.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-limits-tests
    FILES
      engine/tests/test_calc_copper_limits.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-local-tests
    FILES
      engine/tests/test_calc_copper_local.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-necks-tests
    FILES
      engine/tests/test_calc_copper_necks.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-parts-tests
    FILES engine/tests/test_calc_copper_parts.c
  PROGRAM copperline-calc-copper-random-tests
    FILES
      engine/tests/test_calc_copper_random.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-slits-tests
    FILES
      engine/tests/test_calc_copper_slits.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-copper-thin-tests
    FILES
      engine/tests/test_calc_copper_thin.c
      engine/tests/test_calc_copper_drawing.c
  PROGRAM copperline-calc-heat-tests
    FILES
      engine/tests/test_calc_heat.c
      engine/tests/test_calc_copper_drawing.c
      engine/tests/test_calc_heat_drawing.c
  PROGRAM copperline-calc-heat-board-tests
    FILES
      engine/tests/test_calc_heat_board.c
      engine/tests/test_calc_copper_drawing.c
      engine/tests/test_calc_heat_drawing.c

  CASE unit_calc_copper
    RUN copperline-calc-copper-tests
    TIMEOUT 60
  CASE unit_calc_copper_bridges
    RUN copperline-calc-copper-bridges-tests
    TIMEOUT 60
  CASE unit_calc_copper_chains_2
    RUN copperline-calc-copper-chains-tests
    ARGS "2"
    TIMEOUT 60
  CASE unit_calc_copper_chains_5
    RUN copperline-calc-copper-chains-tests
    ARGS "5"
    TIMEOUT 60
  CASE unit_calc_copper_chains_30
    RUN copperline-calc-copper-chains-tests
    ARGS "30"
    TIMEOUT 60
  CASE unit_calc_copper_density
    RUN copperline-calc-copper-density-tests
    TIMEOUT 60
  CASE unit_calc_copper_gaps
    RUN copperline-calc-copper-gaps-tests
    TIMEOUT 60
  CASE unit_calc_copper_ladders
    RUN copperline-calc-copper-ladders-tests
    TIMEOUT 60
  CASE unit_calc_copper_layout
    RUN copperline-calc-copper-layout-tests
    TIMEOUT 60
  CASE unit_calc_copper_limits
    RUN copperline-calc-copper-limits-tests
    TIMEOUT 60
  CASE unit_calc_copper_local
    RUN copperline-calc-copper-local-tests
    TIMEOUT 60
  CASE unit_calc_copper_necks
    RUN copperline-calc-copper-necks-tests
    TIMEOUT 60
  CASE unit_calc_copper_parts
    RUN copperline-calc-copper-parts-tests
    TIMEOUT 60
  CASE unit_calc_copper_random
    RUN copperline-calc-copper-random-tests
    TIMEOUT 60
  CASE unit_calc_copper_slits
    RUN copperline-calc-copper-slits-tests
    TIMEOUT 60
  CASE unit_calc_copper_thin
    RUN copperline-calc-copper-thin-tests
    TIMEOUT 60
  CASE unit_calc_heat
    RUN copperline-calc-heat-tests
    TIMEOUT 60
  CASE unit_calc_heat_board
    RUN copperline-calc-heat-board-tests
    TIMEOUT 60
)
