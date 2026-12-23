# Lossless board reader, copy and track-width edit (#53).
copperline_part(board
  SOURCES
    engine/src/board_format.c
    engine/src/board_lex.c
    engine/src/board_number.c
    engine/src/board_read.c
    engine/src/board_workspace.c
    engine/src/board_edit.c
    engine/src/board_copy.c
    engine/src/board_report.c
    engine/src/board_cli.c
  CONFIGURE engine/cmake/CopperlineBoardConfigure.cmake
  HOSTED .github/checks/board-demos.sh

  COMMAND inspect
    HEADER engine/src/board_cli.h
    HANDLER cp_board_cli_run
    ACCEPTS cp_board_cli_accepts
    USAGE "inspect <board.kicad_pcb> [--part REF | --pad REF.PAD | --net NAME | --layer NAME | --object UUID | --list parts|nets|layers|zones] [--from N] [--limit N]"
  COMMAND roundtrip
    HEADER engine/src/board_cli.h
    HANDLER cp_board_cli_run
    ACCEPTS cp_board_cli_accepts
    USAGE "roundtrip <board.kicad_pcb> --copy <new.kicad_pcb> [--edit-track UUID --edit-width MM]"

  FUZZ board
    FILES engine/tests/fuzz_board.c
    FUNCTION cp_fuzz_board

  PROGRAM copperline-board-tests
    FILES engine/tests/test_board.c
  PROGRAM copperline-board-grammar
    FILES engine/tests/test_board_grammar.c
  PROGRAM copperline-board-workspace-tests
    FILES engine/tests/test_board_workspace.c

  CASE unit_board
    RUN copperline-board-tests
    ARGS "@SOURCE_DIR@/fixtures/boards" "@WORK@"
    TIMEOUT 120
  CASE unit_board_workspace
    RUN copperline-board-workspace-tests
    ARGS "@WORK@"
    TIMEOUT 60
  CASE unit_board_fixtures
    SCRIPT engine/tests/case_board_fixtures.cmake
    DEFINES
      "GRAMMAR_EXE=$<TARGET_FILE:copperline-board-grammar>"
      "FORMATS_DIR=@COPPERLINE_BOARD_FORMATS_DIR@"
    TIMEOUT 120
  CASE unit_board_format_data
    SCRIPT engine/tests/case_board_format_data.cmake
    DEFINES "MODULE=@SOURCE_DIR@/engine/cmake/CopperlineBoardFormat.cmake"
    TIMEOUT 120
  CASE installed_board_inspect
    SCRIPT engine/tests/case_board_inspect.cmake
    TIMEOUT 180
  CASE installed_board_copy
    SCRIPT engine/tests/case_board_copy.cmake
    TIMEOUT 180
  CASE installed_board_edit
    SCRIPT engine/tests/case_board_edit.cmake
    TIMEOUT 180
  CASE installed_board_faults
    SCRIPT engine/tests/case_board_faults.cmake
    TIMEOUT 180
  CASE installed_board_new_format
    SCRIPT engine/tests/case_board_new_format.cmake
    TIMEOUT 300
  CASE installed_board_real_kicad
    SCRIPT engine/tests/case_board_real_kicad.cmake
    REAL_KICAD
    TIMEOUT 240
)
