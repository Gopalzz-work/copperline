# Distance, area, necks and paths of the copper on a board (#58).
copperline_part(geom
  SOURCES
    engine/src/geom_board.c
    engine/src/geom_cover.c
    engine/src/geom_cut.c
    engine/src/geom_exits.c
    engine/src/geom_join.c
    engine/src/geom_math.c
    engine/src/geom_mesh.c
    engine/src/geom_neck.c
    engine/src/geom_net.c
    engine/src/geom_path.c
    engine/src/geom_rim.c
    engine/src/geom_room.c
    engine/src/geom_shape.c

  PROGRAM copperline-geom-tests
    FILES
      engine/tests/test_geom.c
      engine/tests/test_geom_circle.c
      engine/tests/test_geom_faults.c
      engine/tests/test_geom_limits.c
      engine/tests/test_geom_random.c
      engine/tests/test_geom_touch.c
  PROGRAM copperline-geom-board-tests
    FILES
      engine/tests/test_geom_board.c
      engine/tests/test_geom_exits.c
      engine/tests/geom_board_testing.c
      engine/tests/board_index_helpers.c

  CASE unit_geom
    RUN copperline-geom-tests
    ARGS "cases"
    TIMEOUT 60
  CASE unit_geom_board
    RUN copperline-geom-board-tests
    ARGS "@SOURCE_DIR@/fixtures/boards" "@WORK@"
    TIMEOUT 60
  CASE unit_geom_faults
    RUN copperline-geom-tests
    ARGS "faults"
    TIMEOUT 120
  CASE unit_geom_random
    RUN copperline-geom-tests
    ARGS "random"
    TIMEOUT 120
)
