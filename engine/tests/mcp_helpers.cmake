# Shared steps of the installed MCP cases. Each case uses a private root.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)

set(mcp_meta [=["_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}]=])

# Write one tools/call message of the 2026-07-28 revision, without a line end.
function(mcp_call out id tool arguments)
  set(${out} "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"tools/call\",\"params\":{\"name\":\"${tool}\",\"arguments\":${arguments},${mcp_meta}}}" PARENT_SCOPE)
endfunction()

function(mcp_request out id method)
  set(${out} "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"${method}\",\"params\":{${mcp_meta}}}" PARENT_SCOPE)
endfunction()

# The environment of the server and of the command line is the same. An empty
# install directory name means that no KiCad installation is available. The host
# can have one in a fixed directory, so KICAD_CLI then names a file that does not
# exist. The report also names a KiCad in such a directory, so its start must not
# come to the usual limit of 10 seconds on a slow computer: then the two programs
# can report different states.
function(mcp_environment out install)
  set(cli "${base}/missing-bin/kicad-cli${EXE_SUFFIX}")
  set(share "")
  if(NOT install STREQUAL "")
    cp_stub_cli(cli "${install}")
    cp_stub_share(share "${install}")
  endif()
  set(${out} "${CMAKE_COMMAND}" -E env "PATH=${base}/empty"
    "ProgramFiles=${base}/empty" "KICAD_CLI=${cli}" "KICAD_SHARE=${share}"
    "COPPERLINE_KICAD_TIMEOUT_MS=25000" PARENT_SCOPE)
endfunction()

# Send the text to one server process and close its input.
# MCP_ROOT and MCP_OPTIONS of the caller select the root and the options.
function(mcp_session install text)
  mcp_environment(environment "${install}")
  file(WRITE "${base}/input.jsonl" "${text}")
  execute_process(COMMAND ${environment} "${CLI}" mcp --root "${MCP_ROOT}"
      ${MCP_OPTIONS}
    INPUT_FILE "${base}/input.jsonl" WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE session_result OUTPUT_VARIABLE session_out
    ERROR_VARIABLE session_err TIMEOUT 60)
  set(session_result "${session_result}" PARENT_SCOPE)
  set(session_out "${session_out}" PARENT_SCOPE)
  set(session_err "${session_err}" PARENT_SCOPE)
endfunction()

# The same, but the input stays open until the server gave count lines.
function(mcp_held_session install count text)
  mcp_environment(environment "${install}")
  file(WRITE "${base}/input.jsonl" "${text}")
  file(WRITE "${base}/output.jsonl" "")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DFIRST=${base}/input.jsonl"
      "-DOUT=${base}/output.jsonl" "-DCOUNT=${count}"
      -P "${SCRIPTS}/mcp_hold_client.cmake"
    COMMAND ${environment} "${CLI}" mcp --root "${MCP_ROOT}" ${MCP_OPTIONS}
    WORKING_DIRECTORY "${base}/cwd" RESULTS_VARIABLE session_result
    OUTPUT_FILE "${base}/output.jsonl" ERROR_VARIABLE session_err TIMEOUT 120)
  file(READ "${base}/output.jsonl" session_out)
  set(session_result "${session_result}" PARENT_SCOPE)
  set(session_out "${session_out}" PARENT_SCOPE)
  set(session_err "${session_err}" PARENT_SCOPE)
endfunction()

# Send the messages of the text. The one with the ID 1 calls the tool. If the server
# gives a run ID, because the call needs more than two seconds, ask for the result
# as an agent does. Give the last answer in answer and all answers in session_out.
function(mcp_agent install tool text)
  mcp_environment(environment "${install}")
  file(REMOVE "${base}/answer.json")
  file(WRITE "${base}/input.jsonl" "${text}")
  file(WRITE "${base}/output.jsonl" "")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DFIRST=${base}/input.jsonl"
      "-DOUT=${base}/output.jsonl" "-DANSWER=${base}/answer.json" "-DTOOL=${tool}"
      "-DMETA=${mcp_meta}" -P "${SCRIPTS}/mcp_client.cmake"
    COMMAND ${environment} ${MCP_ENVIRONMENT} "${CLI}" mcp --root "${MCP_ROOT}"
      ${MCP_OPTIONS}
    WORKING_DIRECTORY "${base}/cwd" RESULTS_VARIABLE results
    OUTPUT_FILE "${base}/output.jsonl" ERROR_VARIABLE session_err TIMEOUT 60)
  file(READ "${base}/output.jsonl" session_out)
  cp_assert_eq("${results}" "0;0" "${tool}: ${session_err} ${session_out}")
  cp_assert_empty_stderr("${session_err}" "${tool}")
  file(READ "${base}/answer.json" answer)
  set(answer "${answer}" PARENT_SCOPE)
  set(session_out "${session_out}" PARENT_SCOPE)
endfunction()

# Send one call. Give the only answer in answer and its result in envelope. The input
# stays open until the answer is there, as with a usual client. After the end of its
# input, the server gives the work only ten seconds, and a slow computer needs more.
# case_mcp_session.cmake tests the end of the input.
function(mcp_one install label tool arguments)
  mcp_call(line 1 "${tool}" "${arguments}")
  mcp_held_session("${install}" 1 "${line}\n")
  cp_assert_eq("${session_result}" "0;0" "${label}: client and server exit (${session_err})")
  cp_assert_empty_stderr("${session_err}" "${label}")
  cp_json_assert_eq("${session_out}" "1" "${label}: answer ID" id)
  string(JSON envelope ERROR_VARIABLE error GET "${session_out}" result
    structuredContent)
  if(NOT error STREQUAL "NOTFOUND")
    cp_fail("${label}: the answer has no structured result: ${session_out}")
  endif()
  cp_json_assert_eq("${envelope}" "copperline.mcp-result.v1" "${label}" schema)
  cp_json_assert_eq("${envelope}" "${tool}" "${label}" tool)
  cp_json_assert_off("${envelope}" "${label}: a call never verifies a design"
    design_verified)
  cp_json_assert_eq("${envelope}" "none" "${label}: authority" authority)
  cp_json_assert_off("${envelope}" "${label}: changed scope" changed changed)
  cp_json_assert_eq("${envelope}" "[]" "${label}: changed files" changed files)
  # The text block has the same JSON value as the structured result.
  string(JSON text GET "${session_out}" result content 0 text)
  string(JSON same EQUAL "${text}" "${envelope}")
  if(NOT same)
    cp_fail("${label}: the text block and the structured result differ")
  endif()
  set(answer "${session_out}" PARENT_SCOPE)
  set(envelope "${envelope}" PARENT_SCOPE)
endfunction()
