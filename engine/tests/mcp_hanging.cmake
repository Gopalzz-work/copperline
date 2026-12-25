# Run one server session with a kicad-cli stub that hangs. The case script
# starts some of these scripts at the same time, so this script does not use its
# standard streams. It reads NAME-first.jsonl and NAME-second.jsonl from BASE
# and writes NAME.out, NAME.err, NAME.results and NAME.seconds.
cmake_policy(SET CMP0054 NEW)
set(files "${BASE}/${NAME}")
set(ENV{COPPERLINE_KICAD_TIMEOUT_MS} 60000)
set(ENV{COPPERLINE_TEST_WORKER_PID} "${files}.pid")
string(TIMESTAMP start "%s")
set(started "")
if(WAIT GREATER 0)
  set(started "${files}.pid")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DFIRST=${files}-first.jsonl"
    "-DSECOND=${files}-second.jsonl" "-DWAIT=${WAIT}"
    "-DSTARTED=${started}"
    -P "${CMAKE_CURRENT_LIST_DIR}/mcp_feeder.cmake"
  COMMAND "${CLI}" mcp --root "${ROOT}" --time-limit-ms "${LIMIT}"
  WORKING_DIRECTORY "${BASE}/cwd" RESULTS_VARIABLE results
  OUTPUT_FILE "${files}.out" ERROR_FILE "${files}.err" TIMEOUT 60)
string(TIMESTAMP stop "%s")
# With a pause, the time starts when the child starts.
if(NOT started STREQUAL "" AND EXISTS "${started}")
  file(TIMESTAMP "${started}" start "%s")
endif()
math(EXPR elapsed "${stop}-${start}")
file(WRITE "${files}.seconds" "${elapsed}")
file(WRITE "${files}.results" "${results}")
