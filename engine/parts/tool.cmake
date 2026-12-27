# Access to the board operations for agents (#60).
copperline_part(tool
  SOURCES
    engine/src/board_args.c
    engine/src/board_request.c
    engine/src/guide_cli.c
    engine/src/obligation_check.c
    engine/src/obligation_cli.c
    engine/src/refusal.c
    engine/src/request_cli.c
    engine/src/tool_answer.c
    engine/src/tool_call.c
    engine/src/tool_run.c
    engine/src/tool_server.c
    engine/src/tool_table.c

  CONFIGURE engine/cmake/CopperlineGuide.cmake
  COMMAND guide
    HEADER engine/src/guide_cli.h
    HANDLER cp_guide_cli_run
    USAGE "guide"
  COMMAND check
    HEADER engine/src/obligation_cli.h
    HANDLER cp_obligation_cli_run
    ACCEPTS cp_obligation_cli_accepts
    USAGE
      "check obligations <board.kicad_pcb> [--obligation ID] [--from N] [--limit N]"
  COMMAND review
    HEADER engine/src/request_cli.h
    HANDLER cp_request_cli_run
    ACCEPTS cp_request_cli_accepts
    USAGE
      "review <board.kicad_pcb> [--from N] [--limit N]"
      "review <board.kicad_pcb> --request approve|waive|accept|remove|adopt [--target ID] --reason TEXT"

  TOOL read_guide
    HEADER engine/src/guide_cli.h
    DATA cp_tool_read_guide
  TOOL inspect_board
    HEADER engine/src/tool_board.h
    DATA cp_tool_inspect_board
  TOOL view_board
    HEADER engine/src/tool_board.h
    DATA cp_tool_view_board
  TOOL check_obligations
    HEADER engine/src/obligation_cli.h
    DATA cp_tool_check_obligations
  TOOL list_requests
    HEADER engine/src/request_cli.h
    DATA cp_tool_list_requests
  TOOL request_decision
    HEADER engine/src/request_cli.h
    DATA cp_tool_request_decision
  TOOL inspect_run
    HEADER engine/src/tool_own.h
    DATA cp_tool_inspect_run
  TOOL cancel_run
    HEADER engine/src/tool_own.h
    DATA cp_tool_cancel_run

  PROGRAM copperline-tool-tests
    FILES engine/tests/test_tool.c
  PROGRAM copperline-tool-data
    FILES engine/tests/tool_data.c

  CASE unit_tool
    RUN copperline-tool-tests
    ARGS "@SOURCE_DIR@/fixtures/boards/kicad-10/current" "@WORK@"
    TIMEOUT 120
  CASE installed_tool_refusals
    SCRIPT engine/tests/case_tool_refusals.cmake
    DEFINES "TOOL_DATA=$<TARGET_FILE:copperline-tool-data>"
    TIMEOUT 120
  CASE installed_tool_session
    SCRIPT engine/tests/case_tool_session.cmake
    DEFINES "TOOL_DATA=$<TARGET_FILE:copperline-tool-data>"
    TIMEOUT 120
)
