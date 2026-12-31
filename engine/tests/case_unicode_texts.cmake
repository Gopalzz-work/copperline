# inspect, roundtrip and the MCP server accept the texts of real projects.
cmake_policy(SET CMP0011 NEW)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/unicode_helpers.cmake")

set(base "${WORK}/unicode-texts")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_text_project("${base}/project")
cp_snapshot("${base}/project" before)

function(cp_text_run label out_var)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res ${ARGN})
  cp_assert_eq("${res}" "0" "${label} exit (${out}${err})")
  cp_assert_empty_stderr("${err}" "${label}")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

cp_text_run("inventory" out inspect "${base}/project")
cp_json_assert_eq("${out}" "10" "sheets" "project" "sheet_count")
cp_json_assert_eq("${out}" "14" "nets" "project" "nets_count")
set(found FALSE)
foreach(i RANGE 0 9)
  cp_json_get(name error "${out}" "sheets" ${i} "name")
  if(name STREQUAL TEXT_SHEET_NAME)
    set(found TRUE)
  endif()
endforeach()
cp_assert_eq("${found}" "TRUE" "sheet name")
foreach(i RANGE 0 5)
  list(GET TEXT_REFERENCES ${i} reference)
  if(WIN32 AND i EQUAL 5)
    continue()
  endif()
  cp_text_run("part ${i}" out inspect "${base}/project" --part "${reference}")
  cp_text_check_report("${out}" ${i} "${reference}" "part ${i}")
endforeach()

# The C runtime of Windows can replace such an argument, so it is refused.
if(WIN32)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    inspect "${base}/project" --part "${pe}6")
  cp_expect_error("${res}" "${out}" "2" "invalid_input" "usage"
    "argument outside ASCII")
endif()

if(NOT WIN32)
  foreach(i RANGE 0 1)
    cp_text_run("net ${i}" out inspect "${base}/project" --net "${TEXT_NET_${i}}")
    cp_json_assert_on("${out}" "net ${i}" "selection" "found")
    cp_json_assert_eq("${out}" "${TEXT_NET_${i}}" "net ${i} name" "selection" "query")
  endforeach()
endif()

# A copy keeps every byte. An edit changes only the text of the value.
cp_text_run("no-op" out roundtrip "${base}/project" --copy "${base}/noop")
cp_snapshot("${base}/noop" copied)
cp_assert_unchanged("${before}" "${copied}" "no-op bytes")
foreach(i RANGE 0 5)
  if(WIN32 AND NOT TEXT_VALUE_${i} MATCHES "^[ -~]*$")
    continue()
  endif()
  set(copy "${base}/edit-${i}")
  cp_text_run("edit ${i}" out roundtrip "${base}/project" --copy "${copy}"
    --edit-sheet connectivity-mini.kicad_sch --edit-ref TP7
    --edit-value "${TEXT_VALUE_${i}}")
  cp_json_assert_eq("${out}" "${TEXT_VALUE_${i}}" "edit ${i} value" "edit" "new_value")
  file(READ "${base}/project/connectivity-mini.kicad_sch" wanted)
  cp_text_replace(wanted "\"Value\" \"P7\"" "\"Value\" \"${TEXT_FILE_${i}}\"")
  file(READ "${copy}/connectivity-mini.kicad_sch" edited)
  if(NOT edited STREQUAL wanted)
    message(FATAL_ERROR "edit ${i}: the sheet differs from the expected text")
  endif()
  cp_text_run("edit ${i} read" out inspect "${copy}" --part TP7)
  cp_text_check_report("${out}" ${i} TP7 "edit ${i} read")
endforeach()
if(NOT WIN32)
  cp_text_run("edit from a letter outside ASCII" out roundtrip "${base}/project"
    --copy "${base}/edit-back" --edit-sheet connectivity-mini.kicad_sch
    --edit-ref "${pe}6" --edit-value "5k6")
  cp_json_assert_eq("${out}" "${TEXT_VALUE_5}" "old value" "edit" "old_value")
endif()
string(ASCII 127 delete)
foreach(bad IN ITEMS "" "a${delete}b")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${base}/project" --copy "${base}/bad" --edit-ref TP7
    --edit-sheet connectivity-mini.kicad_sch --edit-value "${bad}")
  cp_assert_eq("${res}" "2" "refused value exit (${out})")
  cp_assert_no_partial_output("${base}/bad" "refused value")
endforeach()

# The MCP server reads JSON from standard input, so each host accepts the text.
set(MCP_ROOT "${base}")
mcp_one("${base}/stub" "MCP part" inspect_part
  "{\"project\":\"project\",\"reference\":\"\\u041f6\"}")
cp_json_assert_eq("${envelope}" "${TEXT_VALUE_5}" "MCP part" report selection value)
mcp_one("${base}/stub" "MCP net" inspect_net
  "{\"project\":\"project\",\"name\":\"${omega} \\\"T\\\" e\\u0301\"}")
cp_json_assert_on("${envelope}" "MCP net" report selection found)
mcp_one("${base}/stub" "MCP hidden characters" inspect_part
  "{\"project\":\"project\",\"reference\":\"TP5\"}")
if(NOT answer MATCHES "u202e" OR answer MATCHES "${rlo}")
  message(FATAL_ERROR "the MCP answer hides a bidirectional control: ${answer}")
endif()
mcp_one("${base}/stub" "MCP control character" inspect_net
  "{\"project\":\"project\",\"name\":\"a\\u0085\"}")
cp_json_assert_eq("${envelope}" "invalid_argument" "MCP control character" error reason)

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "source")
message(STATUS "PASS installed_unicode_texts")
