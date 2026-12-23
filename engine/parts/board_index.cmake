# Index of a board and questions about it (#54).
copperline_part(board_index
  SOURCES
    engine/src/board_index.c
    engine/src/board_index_copper.c
    engine/src/board_index_field.c
    engine/src/board_index_layer.c
    engine/src/board_index_net.c
    engine/src/board_index_place.c
    engine/src/board_index_put.c
    engine/src/board_index_query.c
    engine/src/board_index_read.c
    engine/src/board_index_shape.c
    engine/src/board_index_text.c
    engine/src/board_index_update.c
    engine/src/board_index_zone.c
    engine/src/board_inspect.c
    engine/src/board_inspect_object.c
    engine/src/board_inspect_out.c
    engine/src/board_json.c

  FUZZ board-index
    FILES engine/tests/fuzz_board_index.c engine/tests/fuzz_board_compare.c
    FUNCTION cp_fuzz_board_index

  PROGRAM copperline-board-index-tests
    FILES
      engine/tests/test_board_index.c
      engine/tests/board_index_helpers.c
      engine/tests/fuzz_board_compare.c
  PROGRAM copperline-board-speed
    FILES
      engine/tests/test_board_speed.c
      engine/tests/board_index_helpers.c

  CASE unit_board_index
    RUN copperline-board-index-tests
    ARGS "@SOURCE_DIR@/fixtures/boards" "@WORK@"
    TIMEOUT 120
  CASE unit_board_speed
    RUN copperline-board-speed
    ARGS check "@WORK@"
    TIMEOUT 60
  CASE installed_board_inspect_query
    SCRIPT engine/tests/case_board_inspect_query.cmake
    TIMEOUT 120
)
