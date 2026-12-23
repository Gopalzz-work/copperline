# Access to the board operations for agents (#60).
copperline_part(tool
  SOURCES
    engine/src/refusal.c
    engine/src/tool_answer.c
    engine/src/tool_board.c
    engine/src/tool_call.c
    engine/src/tool_own.c
    engine/src/tool_run.c
    engine/src/tool_server.c
    engine/src/tool_table.c

  TOOL inspect_board
    HEADER engine/src/tool_board.h
    DATA cp_tool_inspect_board
  TOOL view_board
    HEADER engine/src/tool_board.h
    DATA cp_tool_view_board
  TOOL inspect_run
    HEADER engine/src/tool_own.h
    DATA cp_tool_inspect_run
  TOOL cancel_run
    HEADER engine/src/tool_own.h
    DATA cp_tool_cancel_run
)
