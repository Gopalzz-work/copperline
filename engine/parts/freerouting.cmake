# Adapter for the external router Freerouting 2.6.0 (#68).
copperline_part(freerouting
  SOURCES
    engine/src/dsn_job.c
    engine/src/dsn_match.c
    engine/src/dsn_build.c
    engine/src/dsn_text.c
    engine/src/dsn_touch.c
    engine/src/dsn_shape.c
    engine/src/dsn_edge.c
    engine/src/dsn_pad.c
    engine/src/dsn_area.c
    engine/src/dsn_board.c
    engine/src/dsn_keep.c
    engine/src/dsn_rules.c
    engine/src/dsn_write.c
    engine/src/ses_geom.c
    engine/src/ses_read.c
    engine/src/ses_check.c
    engine/src/ses_space.c
    engine/src/freerouting_result.c
    engine/src/freerouting_run.c

  FUZZ router-session
    FILES engine/tests/fuzz_ses.c
    FUNCTION cp_fuzz_router_session
  FUZZ router-result
    FILES engine/tests/fuzz_freerouting.c
    FUNCTION cp_fuzz_router_result
  FUZZ router-board
    FILES engine/tests/fuzz_dsn.c
    FUNCTION cp_fuzz_router_board
  FUZZ router-project
    FILES engine/tests/fuzz_dsn.c
    FUNCTION cp_fuzz_router_project

  PROGRAM copperline-ses-tests
    FILES engine/tests/test_ses.c
  PROGRAM copperline-ses-changes
    FILES engine/tests/test_ses_changes.c engine/tests/fuzz_ses.c engine/tests/fuzz_freerouting.c
      engine/tests/fuzz_dsn.c
  PROGRAM copperline-dsn-rules-tests
    FILES engine/tests/test_dsn_rules.c
  PROGRAM copperline-dsn-board-tests
    FILES engine/tests/test_dsn_board.c
  PROGRAM copperline-router-stub
    FILES engine/tests/test_freerouting_stub.c
  PROGRAM copperline-router-tests
    FILES engine/tests/test_freerouting.c
  PROGRAM copperline-router-fault-tests
    FILES engine/tests/test_freerouting.c

  CASE unit_ses
    RUN copperline-ses-tests
    ARGS "@SOURCE_DIR@/fixtures/router"
    TIMEOUT 60
  CASE unit_dsn_rules
    RUN copperline-dsn-rules-tests
    TIMEOUT 60
  CASE unit_dsn_board
    RUN copperline-dsn-board-tests
    TIMEOUT 60
  CASE unit_dsn_board_limit
    RUN copperline-dsn-board-tests
    ARGS limit
    TIMEOUT 60
  CASE unit_ses_changes
    RUN copperline-ses-changes
    ARGS "@SOURCE_DIR@/engine/fuzz/corpus" 20000 router
    TIMEOUT 120
  CASE unit_dsn_changes
    RUN copperline-ses-changes
    ARGS "@SOURCE_DIR@/engine/fuzz/corpus" 10000 board
    TIMEOUT 120
  CASE unit_freerouting
    SCRIPT engine/tests/case_freerouting.cmake
    DEFINES
      "ROUTER_TESTS=$<TARGET_FILE:copperline-router-tests>"
      "ROUTER_STUB=$<TARGET_FILE:copperline-router-stub>"
      "ROUTER_FAULTS=$<TARGET_FILE:copperline-router-fault-tests>"
    TIMEOUT 120
)
