# The private copies of a proof when KiCad does not end: the time limit of KiCad, and for
# the tool of the MCP server a cancellation, its time limit and the end of its input.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/board_proof_helpers.cmake")

function(no_private_files label)
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
endfunction()

fresh()
file(WRITE "${stub}/mode.txt" "wait\n")
start("${PROOF_RACE}" limit check board "${base}/project/proof.kicad_pcb")
cp_assert_eq("${result}" "6" "time limit of KiCad: exit (${err}) ${out}")
cp_json_assert_eq("${out}" "kicad_timeout" "time limit of KiCad" error reason)
cp_json_assert_eq("${out}" "not_checked" "time limit of KiCad" verdict)
object("time limit of KiCad" project/proof.kicad_pcb)
checks_done("time limit of KiCad" 1)
no_private_files("time limit of KiCad")

get_filename_component(MCP_ROOT "${base}" REALPATH)
mcp_environment(environment "")
mcp_call(line 1 prove_board [=[{"board":"project/proof.kicad_pcb"}]=])
file(WRITE "${base}/input.jsonl" "${line}\n")
foreach(mode IN ITEMS cancel limit end)
  fresh()
  file(WRITE "${stub}/mode.txt" "wait\n")
  file(WRITE "${base}/output.jsonl" "")
  set(options "")
  if(mode STREQUAL "limit")
    set(options --time-limit-ms 10000)
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DFIRST=${base}/input.jsonl"
      "-DOUT=${base}/output.jsonl" "-DANSWER=${base}/answer.json" "-DMODE=${mode}"
      "-DSTARTED=${stub}/args.txt" "-DPRIVATE=${temporary}" "-DMETA=${mcp_meta}"
      -P "${SCRIPTS}/board_proof_stop_client.cmake"
    COMMAND ${environment} "TMPDIR=${temporary}" "TMP=${temporary}" "TEMP=${temporary}"
      "KICAD_CLI=${stub}/kicad-cli${EXE_SUFFIX}" "KICAD_SHARE=${base}/stub/share/kicad"
      "${CLI}" mcp --root "${MCP_ROOT}" ${options}
    WORKING_DIRECTORY "${base}/cwd" RESULTS_VARIABLE results
    OUTPUT_FILE "${base}/output.jsonl" ERROR_VARIABLE error TIMEOUT 50)
  string(TIMESTAMP now "%s" UTC)
  file(READ "${base}/output.jsonl" out)
  cp_assert_eq("${results}" "0;0" "${mode}: ${error} ${out}")
  cp_assert_empty_stderr("${error}" "${mode}")
  no_private_files("${mode}")
  checks_done("${mode}" 1)
  file(READ "${base}/answer.json" answer)
  if(mode STREQUAL "cancel")
    cp_json_assert_eq("${answer}" "run_cancelled" "${mode}: ${answer}" result structuredContent error reason)
  elseif(mode STREQUAL "limit")
    cp_json_assert_eq("${answer}" "run_time_limit" "${mode}: ${answer}" result structuredContent error reason)
  else()
    # The work has 10 seconds after the end of the input. The two times have no
    # fractions, so their difference can be one second less.
    math(EXPR seconds "${now} - ${answer}")
    if(seconds LESS 9)
      cp_fail("The server ended ${seconds} seconds after its input")
    endif()
  endif()
endforeach()
