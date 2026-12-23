# Shared result of the physics calculators (#64).
copperline_part(calc
  SOURCES engine/src/calc.c
  PROGRAM copperline-calc-tests
    FILES engine/tests/test_calc.c
  CASE unit_calc
    RUN copperline-calc-tests
    TIMEOUT 30
)
