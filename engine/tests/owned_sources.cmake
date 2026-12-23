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
  engine/src/json_scan.c
  engine/src/circuit_json.c
  engine/src/circuit_graph.c
  engine/src/circuit_inspect.c
  engine/src/circuit_report.c
  engine/src/report.c
  engine/src/text.c
  engine/src/requirements.c
  engine/src/requirements_units.c
  engine/src/requirements_eval.c
  engine/src/requirements_trace.c
  engine/src/requirements_json.c
  engine/src/requirements_operation.c
  engine/src/requirements_report.c
  engine/src/requirements_cli.c
  engine/src/platform/posix.c
  engine/src/platform/list_common.c
)
