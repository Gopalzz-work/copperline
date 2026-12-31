# Batches of board edits (#62).
copperline_part(batch
  SOURCES
    engine/src/board_batch.c
    engine/src/board_batch_apply.c
    engine/src/board_batch_cli.c
    engine/src/board_batch_digest.c
    engine/src/board_batch_edit.c
    engine/src/board_batch_group.c
    engine/src/board_batch_inner.c
    engine/src/board_batch_input.c
    engine/src/board_batch_library.c
    engine/src/board_batch_report.c
    engine/src/board_batch_save.c
    engine/src/board_batch_stage.c
    engine/src/board_batch_survey.c
    engine/src/board_object_box.c
    engine/src/board_object_corner.c
    engine/src/board_object_create.c
    engine/src/board_object_footprint.c
    engine/src/board_object_geom.c
    engine/src/board_object_layer.c
    engine/src/board_object_library.c
    engine/src/board_object_limit.c
    engine/src/board_object_move.c
    engine/src/board_object_order.c
    engine/src/board_object_schema.c
    engine/src/board_object_set.c
    engine/src/board_object_walk.c

  COMMAND eval
    HEADER engine/src/board_batch_cli.h
    HANDLER cp_board_batch_cli_run
    ACCEPTS cp_board_batch_cli_accepts
    USAGE
      "eval <board.kicad_pcb> --base HASH --edits <edits.json> [--preview <new-directory>]"
      "eval <board.kicad_pcb> --base HASH --edit JSON [--edit JSON] [--preview <new-directory>]"
      "eval <board.kicad_pcb> --compare <preview>"

  TOOL edit_board
    HEADER engine/src/board_batch_cli.h
    DATA cp_tool_edit_board
  TOOL compare_board
    HEADER engine/src/board_batch_cli.h
    DATA cp_tool_compare_board

  FUZZ batch
    FILES engine/tests/fuzz_board_batch.c
    FUNCTION cp_fuzz_board_batch

  PROGRAM copperline-board-batch-tests
    FILES engine/tests/test_board_batch.c
  PROGRAM copperline-board-object-tests
    FILES engine/tests/test_board_object.c
  PROGRAM copperline-board-save-tests
    FILES engine/tests/test_board_batch_save.c
  PROGRAM copperline-board-input-tests
    FILES engine/tests/test_board_batch_input.c
  PROGRAM copperline-board-batch
    FILES engine/tests/board_batch_tool.c

  CASE unit_board_batch
    RUN copperline-board-batch-tests
    ARGS "@SOURCE_DIR@/fixtures/boards" "@WORK@"
    TIMEOUT 60
  CASE unit_board_object
    RUN copperline-board-object-tests
    TIMEOUT 60
  CASE unit_board_batch_save
    RUN copperline-board-save-tests
    ARGS "@WORK@"
    TIMEOUT 60
  CASE unit_board_batch_input
    RUN copperline-board-input-tests
    ARGS "@WORK@" "@SOURCE_DIR@"
    TIMEOUT 60
  CASE unit_board_batch_size
    RUN copperline-board-save-tests
    ARGS "@WORK@" "sizes"
    TIMEOUT 120
  CASE unit_board_batch_limits
    RUN copperline-board-save-tests
    ARGS "@WORK@" "limits"
    TIMEOUT 120
  CASE unit_board_batch_growth
    RUN copperline-board-save-tests
    ARGS "@WORK@" "growth"
    TIMEOUT 120
  CASE installed_board_batch_cli
    SCRIPT engine/tests/case_board_batch_cli.cmake
    TIMEOUT 60
  CASE installed_board_batch_large
    SCRIPT engine/tests/case_board_batch_large.cmake
    TIMEOUT 120
  CASE installed_board_batch_copy_limit
    SCRIPT engine/tests/case_board_batch_copy_limit.cmake
    TIMEOUT 120
  CASE installed_board_batch_libraries
    SCRIPT engine/tests/case_board_batch_libraries.cmake
    TIMEOUT 120
  CASE installed_board_batch_review
    SCRIPT engine/tests/case_board_batch_review.cmake
    TIMEOUT 60
  CASE installed_board_batch_save
    SCRIPT engine/tests/case_board_batch_save.cmake
    DEFINES "BATCH_EXE=$<TARGET_FILE:copperline-board-batch>"
    TIMEOUT 60
  CASE installed_board_batch_save_real_kicad
    SCRIPT engine/tests/case_board_batch_save_real_kicad.cmake
    REAL_KICAD
    DEFINES "BATCH_EXE=$<TARGET_FILE:copperline-board-batch>"
    TIMEOUT 240
  CASE installed_board_batch_real_kicad
    SCRIPT engine/tests/case_board_batch_real_kicad.cmake
    REAL_KICAD
    DEFINES "BATCH_EXE=$<TARGET_FILE:copperline-board-batch>"
    TIMEOUT 240
)
