# Compare Copperline with the real KiCad. KiCad must keep an edited track when
# it saves the board again, and both programs must accept and refuse the same
# items. PROFILE selects the board format, and the KiCad must be of that version.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
if(NOT DEFINED REAL_KICAD_CLI OR NOT EXISTS "${REAL_KICAD_CLI}")
  message(FATAL_ERROR "REAL_KICAD_CLI is required")
endif()

if(NOT DEFINED PROFILE)
  set(PROFILE "kicad-10")
endif()
set(boards "${FIXTURES}/boards/${PROFILE}/current")
file(READ "${FIXTURES}/../profiles/${PROFILE}-board.json" json)
string(JSON format GET "${json}" "format")
string(JSON generator GET "${json}" "writers" 0 "generator")
string(JSON generator_version GET "${json}" "writers" 0 "versions" 0)

set(base "${WORK}/board-real-kicad")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/home")
set(source "${boards}/all-objects.kicad_pcb")
set(segment "11111111-aaaa-4aaa-8aaa-000000000001")

# Save a file again with KiCad. KiCad writes a message and returns an error when
# it cannot read it. The error code is not the same in all builds.
function(cp_kicad_save path out_result out_text)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "HOME=${base}/home" "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home" "LC_ALL=C"
      "${REAL_KICAD_CLI}" pcb upgrade --force "${path}"
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  set(${out_result} "${result}" PARENT_SCOPE)
  set(${out_text} "${output}${error}" PARENT_SCOPE)
endfunction()

# The fixtures are what KiCad saves.
foreach(name all-objects zone-defaults)
  file(COPY_FILE "${boards}/${name}.kicad_pcb" "${base}/${name}.kicad_pcb")
  cp_kicad_save("${base}/${name}.kicad_pcb" result message)
  cp_assert_eq("${result}" "0" "KiCad saves ${name}")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${base}/${name}.kicad_pcb")
  cp_assert_eq("${res}" "0" "read ${name} after KiCad saved it (${out})")
endforeach()

# KiCad keeps the edited track. The rest is equal to KiCad's own save of the
# board without the edit.
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${source}"
  --copy "${base}/edited.kicad_pcb" --edit-track "${segment}" --edit-width 0.3)
cp_assert_eq("${res}" "0" "edit the track (${out})")
cp_kicad_save("${base}/edited.kicad_pcb" result message)
cp_assert_eq("${result}" "0" "KiCad saves the edited board")
cp_board_with_width("${base}/all-objects.kicad_pcb" segment "${segment}" 0.25 0.3 expected)
file(READ "${base}/edited.kicad_pcb" got)
# KiCad gives zones without a UUID a new order in each save. Compare the sorted
# objects of the board.
foreach(side expected got)
  string(REPLACE ";" "<semicolon>" objects "${${side}}")
  string(REPLACE "[" "<open>" objects "${objects}")
  string(REPLACE "]" "<close>" objects "${objects}")
  string(REPLACE "\\" "<backslash>" objects "${objects}")
  string(REPLACE "\n\t(" ";(" objects "${objects}")
  string(REGEX REPLACE "\n\\)[\r\n]*$" "" objects "${objects}")
  list(LENGTH objects ${side}_count)
  list(SORT objects)
  set(${side}_objects "${objects}")
endforeach()
if(expected_count LESS 40 OR NOT "${got_objects}" STREQUAL "${expected_objects}")
  message(FATAL_ERROR "KiCad changed more than the edited track (${expected_count} and ${got_count} objects)")
endif()

# Accepted and refused items. Each case adds one item to a small board. A refused
# case has the item, the Copperline reason, the path of the unknown item or the
# problem in the Copperline report, and the problem in the KiCad message.
set(good "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (net \"\") (uuid \"22222222-0000-4000-8000-000000000001\"))")
set(accepted
  "${good}"
  "\n# a comment ( \"\n${good}"
  "(segment (start 1e0 2.) (end .3e1 4) (width 0.2) (layer F.Cu))"
  "(segment (start -99999999 2) (end 3 99999999999) (width 0.2) (layer \"F.Cu\"))"
  "(gr_text \"a\\\"b\\\\ \\x41 \\101\" (at 0 0) (layer \"F.Cu\") (effects (font (size 1 1) (thickness 0.1))))"
  "(net_class \"Default\" \"\" (clearance 0.2) (trace_width 0.2) (via_dia 0.6) (via_drill 0.3))"
  "(segment locked (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
  "(footprint \"a:b\" (layer \"F.Cu\") (at 0 0) (jumper_pad_groups () (\"1\" \"2\")))"
  "(footprint \"a:b\" (layer \"F.Cu\") (at 0 0) (jumper_pad_groups (\"1\" \"2\") () (\"3\") ()))"
  "(footprint \"a:b\" (layer \"F.Cu\") (at 0 0) (jumper_pad_groups ()))"
  "(setup (pcbplotparams (svguseinch no) (excludeedgelayer true) (viasonmask yes) (hpglpennumber 1) (hpglpenspeed 20) (hpglpenoverlay 2) (pscolor blue) (plotinvisibletext false)))")
set(refused
  "(future_item 1)"
    unknown_board_items "kicad_pcb/future_item" "Unknown token 'future_item'"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (future_item 1))"
    unknown_board_items "kicad_pcb/segment/future_item" "Expecting start, end, width, layer.* Got ''symbol''"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (drill 0.3))"
    unknown_board_items "kicad_pcb/segment/drill" "Expecting start, end, width, layer.* Got ''drill''"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") future)"
    unknown_board_items "kicad_pcb/segment/future" "Expecting ''\\(''"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (locked maybe))"
    unknown_board_items "kicad_pcb/segment/locked/maybe" "Expecting yes or no"
  "(segment (start 1 2 3) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
    unknown_board_items "kicad_pcb/segment/start/3" "Expecting ''\\)''"
  "(segment (start +1 2) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
    malformed_board "cannot read this length" "Invalid floating point number"
  "(segment (start 1 2) (end 3 1e400) (width 0.2) (layer \"F.Cu\"))"
    malformed_board "cannot read this length" "Invalid floating point number"
  "(via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (width 1))"
    unknown_board_items "kicad_pcb/via/width" "Expecting blind, micro, at.* Got ''width''"
  "(gr_line (start 1 2) (end 3 4) (stroke (width 0.1) (type wavy)) (layer \"F.Cu\"))"
    unknown_board_items "kicad_pcb/gr_line/stroke/type/wavy" "Expecting solid, dash"
  "(gr_text \"a\nb\" (at 0 0) (layer \"F.Cu\"))"
    malformed_board "no closing quote" "Unterminated delimited string"
  "(segment (start 1 2)"
    malformed_board "ends before the board is complete" "Expecting ''\\(''"
  "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\"))"
    unknown_board_items "kicad_pcb/pad" "Unknown token 'pad'"
  "()"
    unknown_board_items "kicad_pcb/*none" "Unknown token '\\)'"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") ())"
    unknown_board_items "kicad_pcb/segment/*none" "Expecting start, end, width, layer.* Got ''\\)''"
  "(group \"\" ())"
    unknown_board_items "kicad_pcb/group/*none" "Expecting uuid, locked"
  "(general ())"
    unknown_board_items "kicad_pcb/general/*none" "Expecting ''\\(''"
  "(setup (pcbplotparams (viasonmask maybe)))"
    unknown_board_items "kicad_pcb/setup/pcbplotparams/viasonmask/maybe" "Expecting true, false, yes, or no"
  "(setup (pcbplotparams (hpglpennumber one)))"
    unknown_board_items "kicad_pcb/setup/pcbplotparams/hpglpennumber/one" "Expecting ''number''")

macro(cp_inspect_item kind)
  set(file "${base}/${kind}-${index}.kicad_pcb")
  file(WRITE "${file}" "(kicad_pcb (version ${format}) (generator \"${generator}\") (generator_version \"${generator_version}\")
(general (thickness 1.6)) (paper \"A4\")
(layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))
(net 0 \"\")
${CASE_ITEM}
)\n")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${file}")
  cp_kicad_save("${file}" result message)
endmacro()

set(index 0)
foreach(CASE_ITEM IN LISTS accepted)
  cp_inspect_item(accepted)
  cp_assert_eq("${res}" "0" "Copperline accepts: ${CASE_ITEM} (${out})")
  cp_assert_eq("${result}" "0" "KiCad accepts: ${CASE_ITEM} (${message})")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${file}")
  cp_assert_eq("${res}" "0" "Copperline reads what KiCad saved: ${CASE_ITEM} (${out})")
  # KiCad keeps every empty group.
  file(READ "${file}" text)
  string(REGEX MATCHALL "\\(\\)" written "${CASE_ITEM}")
  string(REGEX MATCHALL "\\(\\)" kept "${text}")
  cp_assert_eq("${kept}" "${written}" "empty groups after KiCad saved: ${CASE_ITEM}")
  math(EXPR index "${index}+1")
endforeach()

set(index 0)
while(NOT "${refused}" STREQUAL "")
  list(POP_FRONT refused CASE_ITEM reason detail kicad_problem)
  if("${kicad_problem}" STREQUAL "")
    message(FATAL_ERROR "A refused case does not have four fields: ${CASE_ITEM}")
  endif()
  cp_inspect_item(refused)
  if("${reason}" STREQUAL "unknown_board_items")
    cp_expect_error("${res}" "${out}" 4 unsupported_format "${reason}" "Copperline refuses: ${CASE_ITEM}")
    cp_json_assert_eq("${out}" "1" "one unknown item: ${CASE_ITEM}" "unknown_items" "total")
    cp_json_assert_eq("${out}" "${detail}" "the unknown item: ${CASE_ITEM}"
      "unknown_items" "items" 0 "path")
  else()
    cp_expect_error("${res}" "${out}" 2 invalid_input "${reason}" "Copperline refuses: ${CASE_ITEM}")
    cp_json_assert_match("${out}" "${detail}" "the problem: ${CASE_ITEM}" "error" "message")
  endif()
  if("${result}" STREQUAL "0" OR NOT "${message}" MATCHES "Failed to load board: ${kicad_problem}")
    message(FATAL_ERROR "KiCad must refuse '${CASE_ITEM}' with '${kicad_problem}' (${result}): ${message}")
  endif()
  math(EXPR index "${index}+1")
endwhile()
cp_assert_eq("${index}" "19" "number of refused cases")
message(STATUS "PASS installed_board_real_kicad")
