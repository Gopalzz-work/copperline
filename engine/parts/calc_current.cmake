# Voltage drop, current density and temperature of a board (#70).
copperline_part(calc_current
  SOURCES
    engine/src/calc_copper.c
    engine/src/calc_copper_flow.c
    engine/src/calc_copper_mesh.c
    engine/src/calc_copper_net.c
    engine/src/calc_copper_peak.c
    engine/src/calc_copper_shape.c
    engine/src/calc_copper_sheet.c
    engine/src/calc_copper_tree.c
    engine/src/calc_heat.c

  PROGRAM copperline-calc-copper-tests
    FILES engine/tests/test_calc_copper.c
  PROGRAM copperline-calc-copper-density-tests
    FILES engine/tests/test_calc_copper_density.c
  PROGRAM copperline-calc-copper-layout-tests
    FILES engine/tests/test_calc_copper_layout.c
  PROGRAM copperline-calc-copper-limits-tests
    FILES engine/tests/test_calc_copper_limits.c
  PROGRAM copperline-calc-copper-necks-tests
    FILES engine/tests/test_calc_copper_necks.c
  PROGRAM copperline-calc-copper-parts-tests
    FILES engine/tests/test_calc_copper_parts.c
  PROGRAM copperline-calc-heat-tests
    FILES engine/tests/test_calc_heat.c
  PROGRAM copperline-calc-heat-board-tests
    FILES engine/tests/test_calc_heat_board.c

  CASE unit_calc_copper
    RUN copperline-calc-copper-tests
    TIMEOUT 60
  CASE unit_calc_copper_density
    RUN copperline-calc-copper-density-tests
    TIMEOUT 60
  CASE unit_calc_copper_layout
    RUN copperline-calc-copper-layout-tests
    TIMEOUT 60
  CASE unit_calc_copper_limits
    RUN copperline-calc-copper-limits-tests
    TIMEOUT 60
  CASE unit_calc_copper_necks
    RUN copperline-calc-copper-necks-tests
    TIMEOUT 60
  CASE unit_calc_copper_parts
    RUN copperline-calc-copper-parts-tests
    TIMEOUT 60
  CASE unit_calc_heat
    RUN copperline-calc-heat-tests
    TIMEOUT 60
  CASE unit_calc_heat_board
    RUN copperline-calc-heat-board-tests
    TIMEOUT 60
)
