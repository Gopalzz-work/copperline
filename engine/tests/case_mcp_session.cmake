# The installed MCP server: protocol errors, path confinement, refused
# authority, limits, cancellation and closed streams.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/mcp-session")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/root/sub"
  "${base}/outside")
set(root "${base}/root")
set(MCP_ROOT "${root}")
set(MCP_OPTIONS "")
set(hang "${base}/hang")
set(worker "${base}/worker.pid")
cp_install_stub("${base}/kicad" "10.0.9" "${part_commit}")
cp_install_stub("${hang}" "10.0.9" "${part_commit}")
file(WRITE "${hang}/bin/stub-hang-descendant" "hang\n")
cp_prepare_project("${root}/project")
cp_prepare_project("${base}/outside/project")
file(COPY "${FIXTURES}/requirements" "${FIXTURES}/circuit-json"
  DESTINATION "${root}")
file(COPY "${FIXTURES}/requirements/requirements-resolved.json"
  "${part_records}/resistor.json" DESTINATION "${base}/outside")
set(check_file [=[{"file":"requirements/requirements-resolved.json"}]=])

function(expect_text text label)
  string(FIND "${session_out}" "${text}" position)
  if(position EQUAL -1)
    cp_fail("${label}: no ${text} in ${session_out}")
  endif()
endfunction()

function(expect_no_text text label)
  string(FIND "${session_out}" "${text}" position)
  if(NOT position EQUAL -1)
    cp_fail("${label}: ${text} in ${session_out}")
  endif()
endfunction()

# Each line of standard output must be one JSON-RPC message.
function(expect_lines count label)
  set(rest "${session_out}")
  set(found 0)
  while(NOT rest STREQUAL "")
    string(FIND "${rest}" "\n" end)
    if(end EQUAL -1)
      cp_fail("${label}: the last answer has no line end")
    endif()
    string(SUBSTRING "${rest}" 0 ${end} line)
    cp_json_assert_eq("${line}" "2.0" "${label}: answer" jsonrpc)
    math(EXPR end "${end}+1")
    string(SUBSTRING "${rest}" ${end} -1 rest)
    math(EXPR found "${found}+1")
  endwhile()
  cp_assert_eq("${found}" "${count}" "${label}: number of answers")
endfunction()

# Session of the revisions with initialize
set(ping [=[{"jsonrpc":"2.0","id":%,"method":"ping"}]=])
string(REPLACE "%" "10" ping_10 "${ping}")
set(initialize [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"case","version":"1"}}}]=])
set(initialized [=[{"jsonrpc":"2.0","method":"notifications/initialized"}]=])
mcp_session("${base}/kicad" "${initialize}
{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}
${initialized}
{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/list\"}
{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"inspect_project\",\"arguments\":{\"project\":\"project\"}}}
${ping_10}
${ping_10}
")
cp_assert_eq("${session_result}" "0" "session exit (${session_err})")
cp_assert_empty_stderr("${session_err}" "session")
expect_lines(6 "session")
expect_text([=["id":1,"result":{"protocolVersion":"2025-11-25"]=] "initialize")
expect_text([=["id":2,"error":{"code":-32600]=] "before initialized")
expect_text([=["id":3,"result":{"tools":[{"name":"inspect_project"]=] "list")
# A build without board parts has no command "guide", and only the eleven tools
# of the first release.
execute_process(COMMAND "${CLI}" guide OUTPUT_VARIABLE guide ERROR_QUIET)
string(REGEX MATCHALL "\"inputSchema\"" tools "${session_out}")
list(LENGTH tools tools)
if(guide MATCHES "\"reason\":\"usage\"" AND NOT tools EQUAL 11
   OR NOT guide MATCHES "\"reason\":\"usage\"" AND NOT tools GREATER 11)
  cp_fail("The server offers ${tools} tools, and the command 'guide' gives ${guide}")
endif()
expect_text([=["id":4,"result":{"content":[{"type":"text"]=] "call")
expect_text([=["id":10,"result":{}}]=] "ping")
expect_text([=["id":10,"error":{"code":-32600]=] "repeated ID")

# Malformed input does not stop the server.
mcp_request(discover 7 "server/discover")
string(REPEAT "x" 70000 long)
string(REPEAT "[" 40 deep)
mcp_session("" "{\"jsonrpc\":
[${ping_10}]
{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"ping\"}
{\"jsonrpc\":\"2.0\",\"id\":1,\"id\":2,\"method\":\"ping\"}
${deep}
\"${long}\"
${discover}
")
cp_assert_eq("${session_result}" "0" "malformed exit")
expect_lines(7 "malformed")
expect_text([=["id":7,"result":{"resultType":"complete"]=] "after bad input")
string(REGEX MATCHALL "\"code\":-32600" matches "${session_out}")
list(LENGTH matches count)
cp_assert_eq("${count}" "5" "invalid requests")

# No tool approves, names a reviewer, runs a command or changes a version.
set(calls "")
set(index 0)
foreach(tool IN ITEMS approve waive sign_off review shell exec tsx eval
    upgrade_preview switch_version install roundtrip export unknown)
  math(EXPR index "${index}+1")
  mcp_call(line "${index}" "${tool}" [=[{"command":"touch created"}]=])
  string(APPEND calls "${line}\n")
endforeach()
mcp_session("${base}/kicad" "${calls}")
expect_lines(14 "refused tools")
string(REGEX MATCHALL "\"code\":-32602,\"message\":\"Unsupported operation: "
  matches "${session_out}")
list(LENGTH matches count)
cp_assert_eq("${count}" "13" "unsupported operations")
foreach(arguments IN ITEMS
    [=[{"record":"r.json","reviewer":"R. Example"}]=]
    [=[{"record":"r.json","approve":true}]=]
    [=[{"record":"r.json","command":"id"}]=]
    [=[{"record":"r.json","kicad_cli":"/bin/true"}]=])
  mcp_one("${base}/kicad" "refused argument ${arguments}" check_part
    "${arguments}")
  cp_json_assert_eq("${envelope}" "invalid_argument" "${arguments}" error reason)
  cp_json_assert_eq("${envelope}" "2" "${arguments}" exit_status)
endforeach()

# Paths outside the root
if(WIN32)
  file(TO_NATIVE_PATH "${root}/link" link)
  file(TO_NATIVE_PATH "${base}/outside" target)
  execute_process(COMMAND cmd /c mklink /J "${link}" "${target}"
    RESULT_VARIABLE result OUTPUT_QUIET)
  cp_assert_eq("${result}" "0" "junction")
else()
  cp_require_symlink("${base}/outside" "${root}/link" "directory link")
  cp_require_symlink("${base}/outside/requirements-resolved.json"
    "${root}/sub/file.json" "file link")
  cp_require_symlink("${root}/requirements" "${root}/inside" "link in the root")
endif()
set(escapes "../outside" "${base}/outside" "link" "/etc/passwd" "link/project"
  "project/../../outside" "C:/Windows/win.ini" "c:x.json"
  "//server/share/x.json" "//./pipe/x" "project/x.json:stream")
if(NOT WIN32)
  list(APPEND escapes "sub/file.json" "inside/requirements-resolved.json")
endif()
set(escape_count 0)
foreach(path IN LISTS escapes)
  foreach(row IN ITEMS inspect_project|project inspect_circuit_json|file
      check_requirements|file check_part|record check_rails|model check_schematic|project
      check_schematic|expectation)
    string(REPLACE "|" ";" row "${row}")
    list(GET row 0 tool)
    list(GET row 1 name)
    # This tool needs both paths, so the other one is inside the root.
    set(other "")
    if(tool STREQUAL "check_schematic")
      set(other ",\"expectation\":\"project/expectation.json\"")
      if(name STREQUAL "expectation")
        set(other ",\"project\":\"project\"")
      endif()
    endif()
    mcp_one("${base}/kicad" "escape ${tool} ${name} ${path}" "${tool}"
      "{\"${name}\":\"${path}\"${other}}")
    cp_json_assert_eq("${envelope}" "path_escape" "${tool} ${path}" error reason)
    cp_json_assert_type("${envelope}" "NULL" "${tool} ${path}" report)
    math(EXPR escape_count "${escape_count}+1")
  endforeach()
endforeach()
if(WIN32)
  # The cleanup of the test root cannot delete a junction.
  execute_process(COMMAND cmd /c rmdir "${link}" RESULT_VARIABLE result
    OUTPUT_QUIET)
  cp_assert_eq("${result}" "0" "junction removal")
  if(NOT EXISTS "${base}/outside/requirements-resolved.json")
    cp_fail("the junction removal changed its target")
  endif()
endif()
if(escape_count LESS 77)
  cp_fail("only ${escape_count} path cases ran")
endif()
foreach(path IN ITEMS "NUL" "sub/con.json" "COM1" "sub/." "sub//x" "x." "x ")
  mcp_one("${base}/kicad" "name ${path}" check_requirements
    "{\"file\":\"${path}\"}")
  cp_json_assert_eq("${envelope}" "invalid_path" "name ${path}" error reason)
endforeach()
mcp_call(line 1 check_requirements [=[{"file":"\\\\server\\share\\x"}]=])
mcp_session("" "${line}\n")
expect_text([=["reason":"path_escape"]=] "UNC path")
mcp_one("${base}/kicad" "reviewed path" check_part
  [=[{"record":"requirements/brief.md","reviewed":"../outside/resistor.json"}]=])
cp_json_assert_eq("${envelope}" "path_escape" "reviewed path" error reason)

# The report limit gives the full size and no part of the report.
set(MCP_OPTIONS --report-limit-bytes 4096)
mcp_one("" "report limit" inspect_circuit_json
  [=[{"file":"circuit-json/dual-follower.json"}]=])
cp_json_assert_on("${envelope}" "report limit" report_truncated)
cp_json_assert_eq("${envelope}" "4169" "report limit" report_bytes)
cp_json_assert_type("${envelope}" "NULL" "report limit" report)
cp_json_assert_eq("${envelope}" "report_limit" "report limit" report_omitted
  reason)
cp_json_assert_type("${envelope}" "NULL" "report limit" error)
cp_json_assert_off("${answer}" "report limit" result isError)

# A child process that hangs: time limit, cancellation and end of input. The
# sessions run at the same time, because the end of input takes ten seconds. The
# child must start before the time limit of 5 seconds, also on a slow computer.
function(hanging_input name first second)
  file(WRITE "${base}/${name}-first.jsonl" "${first}")
  file(WRITE "${base}/${name}-second.jsonl" "${second}")
endfunction()

function(hanging_result name)
  file(READ "${base}/${name}.results" results)
  file(READ "${base}/${name}.err" session_err)
  file(READ "${base}/${name}.out" session_out)
  file(READ "${base}/${name}.seconds" elapsed)
  cp_assert_eq("${results}" "0;0" "${name} (${session_err})")
  cp_assert_empty_stderr("${session_err}" "${name}")
  if(NOT EXISTS "${base}/${name}.pid")
    cp_fail("${name}: the hanging process did not start")
  endif()
  set(session_out "${session_out}" PARENT_SCOPE)
  set(elapsed "${elapsed}" PARENT_SCOPE)
endfunction()

mcp_call(slow 1 inspect_project [=[{"project":"project"}]=])
mcp_call(fast 2 check_requirements "${check_file}")
string(REPLACE "%" "3" ping_3 "${ping}")
set(cancel [=[{"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":1,"reason":"case"}}]=])
hanging_input(cancel "${slow}\n${fast}\n" "${ping_3}\n${cancel}\n")
hanging_input(limit "${slow}\n${fast}\n" "${ping_3}\n")
hanging_input(close "${slow}\n" "${slow}\n")
mcp_environment(environment "${hang}")
set(hanging ${environment} "${CMAKE_COMMAND}" "-DBASE=${base}" "-DCLI=${CLI}"
  "-DROOT=${root}")
set(script -P "${SCRIPTS}/mcp_hanging.cmake")
execute_process(
  COMMAND ${hanging} -DNAME=cancel -DWAIT=2 -DLIMIT=120000 ${script}
  COMMAND ${hanging} -DNAME=limit -DWAIT=6 -DLIMIT=5000 ${script}
  COMMAND ${hanging} -DNAME=close -DWAIT=0 -DLIMIT=120000 ${script}
  RESULTS_VARIABLE results ERROR_VARIABLE hanging_err TIMEOUT 90)
cp_assert_eq("${results}" "0;0;0" "hanging sessions (${hanging_err})")

hanging_result(cancel)
expect_lines(2 "cancel")
expect_no_text([=["id":1,]=] "no answer after a cancellation")
expect_text([=["id":3,"result":{}}]=] "ping during the operation")
expect_text([=["id":2,"result":{"resultType"]=] "call after the cancellation")
string(FIND "${session_out}" "\"id\":3," ping_at)
string(FIND "${session_out}" "\"id\":2," call_at)
if(ping_at GREATER call_at)
  cp_fail("the ping waited for the operation")
endif()
if(elapsed GREATER 15)
  cp_fail("the cancellation took ${elapsed} seconds")
endif()

hanging_result(limit)
expect_lines(3 "time limit")
expect_text([=["reason":"operation_time_limit"]=] "time limit")
expect_text([=["exit_status":6,"complete":false,"verdict":"error"]=]
  "time limit")
expect_text([=["id":2,"result":{"resultType"]=] "call after the time limit")

hanging_result(close)
expect_text([=["id":1,"error":{"code":-32600]=] "ID in progress")
expect_text([=["id":1,"error":{"code":-31001]=] "end of input")
if(elapsed LESS 8 OR elapsed GREATER 25)
  cp_fail("the server closed after ${elapsed} seconds")
endif()

# A signal ends the server and the process group of kicad-cli.
if(NOT WIN32)
  file(WRITE "${base}/first.jsonl" "${slow}\n")
  file(REMOVE "${worker}")
  mcp_environment(environment "${hang}")
  execute_process(COMMAND ${environment} "COPPERLINE_KICAD_TIMEOUT_MS=60000"
      "COPPERLINE_TEST_WORKER_PID=${worker}"
      /bin/sh "${SCRIPTS}/mcp_signal.sh" "${CLI}" "${root}"
      "${base}/first.jsonl" "${worker}"
    WORKING_DIRECTORY "${base}/cwd" RESULT_VARIABLE result
    OUTPUT_VARIABLE signal_out ERROR_VARIABLE signal_err TIMEOUT 60)
  cp_assert_eq("${result}" "0" "signal (${signal_out}${signal_err})")
endif()

# A reader that goes away ends the server with exit 1.
set(MCP_OPTIONS "")
mcp_request(list 1 "tools/list")
set(lists "")
foreach(index RANGE 1 40)
  mcp_request(list "${index}" "tools/list")
  string(APPEND lists "${list}\n")
endforeach()
file(WRITE "${base}/lists.jsonl" "${lists}")
execute_process(COMMAND "${CLI}" mcp --root "${root}"
  COMMAND "${CMAKE_COMMAND}" -E true
  INPUT_FILE "${base}/lists.jsonl" RESULTS_VARIABLE results
  OUTPUT_VARIABLE session_out ERROR_VARIABLE session_err TIMEOUT 60)
cp_assert_eq("${results}" "1;0" "closed output pipe")
cp_assert_empty_stderr("${session_err}" "closed output pipe")

# Usage errors go to standard error, so a client never reads them as messages.
file(WRITE "${root}/plain.txt" "text\n")
foreach(row IN ITEMS "" "--root" "--root|${base}/absent"
    "--root|${root}/plain.txt" "--root|${root}|--root|${root}"
    "--root|${root}|--time-limit-ms|99" "--root|${root}|--time-limit-ms|600001"
    "--root|${root}|--time-limit-ms|1e3"
    "--root|${root}|--report-limit-bytes|4095"
    "--root|${root}|--report-limit-bytes|4194305"
    "--root|${root}|--allow-write|yes" "--root|${root}|extra")
  string(REPLACE "|" ";" row "${row}")
  cp_run("${base}/cwd" out err result "${CLI}" mcp ${row})
  cp_assert_eq("${result}" "2" "usage ${row}")
  cp_assert_eq("${out}" "" "usage ${row}: standard output")
  cp_assert_match("${err}" "copperline mcp: .*Usage: copperline mcp --root"
    "usage ${row}")
endforeach()
cp_run("${base}/cwd" out err result "${CLI}" mcp --help)
cp_assert_eq("${result}" "0" "help")
cp_assert_match("${out}" "2026-07-28, 2025-11-25 and 2025-06-18" "help")
file(GLOB created "${base}/cwd/*")
cp_assert_eq("${created}" "" "no created file")
message(STATUS "PASS installed_mcp_session (${escape_count} path cases)")
