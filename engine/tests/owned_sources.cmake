# Owned production engine sources measured by the hosted POSIX coverage gate.
# platform/win32.c is compiled and tested by the required Windows job.
set(CP_OWNED_ENGINE_SOURCES
  engine/src/main.c
  engine/src/inspect.c
  engine/src/roundtrip.c
  engine/src/toolchain.c
  engine/src/kicad_adapter.c
  engine/src/sexpr.c
  engine/src/json_parse.c
  engine/src/report.c
  engine/src/text.c
  engine/src/board_format.c
  engine/src/board_lex.c
  engine/src/board_number.c
  engine/src/board_read.c
  engine/src/board_workspace.c
  engine/src/board_edit.c
  engine/src/board_copy.c
  engine/src/board_report.c
  engine/src/board_cli.c
  engine/src/platform/posix.c
  engine/src/platform/list_common.c
)
