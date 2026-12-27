# Recognition of common circuits on a board, and their obligations (#57).
copperline_part(recognise
  SOURCES
    engine/src/recognise.c
    engine/src/recognise_circuit.c
    engine/src/recognise_diode.c
    engine/src/recognise_guard.c
    engine/src/recognise_identity.c
    engine/src/recognise_name.c
    engine/src/recognise_order.c
    engine/src/recognise_pair.c
    engine/src/recognise_part.c
    engine/src/recognise_pin.c
    engine/src/recognise_power.c
    engine/src/recognise_proof.c
    engine/src/recognise_report.c
    engine/src/recognise_signal.c
  HOSTED .github/checks/board-recognition.sh

  PROGRAM copperline-recognise-tests
    FILES
      engine/tests/test_recognise.c
      engine/tests/recognise_board.c
      engine/tests/recognise_cases.c
      engine/tests/recognise_list.c

  CASE unit_recognise
    RUN copperline-recognise-tests
    ARGS "@SOURCE_DIR@/fixtures/recognition" "@SOURCE_DIR@/profiles/layout-starter.json"
    TIMEOUT 120

  PROGRAM copperline-recognise-property-tests
    FILES
      engine/tests/test_recognise_property.c
      engine/tests/recognise_board.c
      engine/tests/recognise_list.c

  CASE unit_recognise_property
    RUN copperline-recognise-property-tests
    TIMEOUT 120
)
