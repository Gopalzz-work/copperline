# KiCad that starts too slowly, and a refusal that a test must not count as a result.
# The private copies of a proof when KiCad does not end: the time limit of KiCad, and for
# the tool of the MCP server a cancellation, its time limit and the end of its input.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/board_proof_helpers.cmake")
include("${SCRIPTS}/board_proof_answer.cmake")

function(no_private_files label)
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
endfunction()

# The two answers have the verdict "not_checked". Only the second one is a result.
function(fault label expected status json)
  cp_proof_fault(got "${status}" "${json}")
  cp_assert_eq("${got}" "${expected}" "${label}: ${json}")
endfunction()
fresh()
file(WRITE "${stub}/mode.txt" "slow-start\n")
start("COPPERLINE_KICAD_TIMEOUT_MS=500" "${CLI}" check board
  "${base}/project/proof.kicad_pcb" --report full)
cp_assert_eq("${result}" "6" "slow start: exit (${err}) ${out}")
cp_json_assert_eq("${out}" "not_checked" "slow start" verdict)
fault("slow start" "refused: timeout" "${result}" "${out}")
no_private_files("slow start")
fresh()
file(REMOVE "${base}/project/proof.kicad_sch")
file(READ "${stub}/answers/report.json" report)
string(JSON report SET "${report}" schematic_parity "[]")
file(WRITE "${stub}/answers/report.json" "${report}")
prove("no schematic" 3 not_checked)
fault("finished proof" "" 3 "${out}")
fault("other exit code" "exit code with not_checked" 0 "${out}")
fault("stopped command" "exit code with not_checked" "Process terminated due to timeout" "${out}")
string(JSON other SET "${out}" verdict "\"pass\"")
fault("verdict pass" "exit code with pass" 3 "${other}")
fault("verdict pass with its exit code" "" 0 "${other}")
string(JSON other SET "${out}" verdict "\"unknown\"")
fault("verdict without a meaning" "unknown verdict" 3 "${other}")
string(JSON other REMOVE "${out}" problems)
fault("no list of problems" "no problems" 3 "${other}")
fault("no output" "not a proof" 3 "")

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
