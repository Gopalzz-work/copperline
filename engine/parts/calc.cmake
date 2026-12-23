# Physics calculators: impedance, vias and return current (#64).
copperline_part(calc
  SOURCES
    engine/src/calc.c
    engine/src/calc_field.c
    engine/src/calc_field_grid.c
    engine/src/calc_field_solve.c
    engine/src/calc_field_width.c
    engine/src/calc_return.c
    engine/src/calc_via.c

  PROGRAM copperline-calc-tests
    FILES engine/tests/test_calc.c
  PROGRAM copperline-calc-field-tests
    FILES engine/tests/test_calc_field.c
  PROGRAM copperline-calc-field-band-tests
    FILES engine/tests/test_calc_field_band.c
  PROGRAM copperline-calc-field-width-tests
    FILES engine/tests/test_calc_field_width.c
  PROGRAM copperline-calc-via-tests
    FILES engine/tests/test_calc_via.c
  PROGRAM copperline-calc-return-tests
    FILES engine/tests/test_calc_return.c
  PROGRAM copperline-calc-examples-tests
    FILES engine/tests/test_calc_examples.c

  CASE unit_calc
    RUN copperline-calc-tests
    TIMEOUT 30
  CASE unit_calc_field
    RUN copperline-calc-field-tests
    TIMEOUT 120
  CASE unit_calc_field_band
    RUN copperline-calc-field-band-tests
    TIMEOUT 120
  CASE unit_calc_field_width
    RUN copperline-calc-field-width-tests
    TIMEOUT 120
  CASE unit_calc_via
    RUN copperline-calc-via-tests
    TIMEOUT 30
  CASE unit_calc_return
    RUN copperline-calc-return-tests
    TIMEOUT 30
  CASE unit_calc_examples
    RUN copperline-calc-examples-tests
    TIMEOUT 120
)
