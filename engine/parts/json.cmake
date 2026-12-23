# Exact copies of the JSON reader, the text output and the sort of Phase 1. Delete
# this file when Phase 1 is merged into this branch and registers them (#55).
copperline_part(json
  SOURCES
    engine/src/json_scan.c
    engine/src/json_pull.c
    engine/src/sink.c
    engine/src/index_sort.c
)
