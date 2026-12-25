# Ticket #14: a new layout for one existing sheet. The result is a copy of the
# project with other coordinates in that sheet only. The command needs no KiCad.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/relayout")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")

# The source project has an unfitted part, open pins, two instances of one
# sheet, a directory with files and a file that is not text.
set(kicad "${base}/kicad")
cp_part_install("${kicad}")
file(COPY_FILE "${FIXTURES}/schematic/share/kicad/symbols/power.kicad_sym"
  "${kicad}/share/kicad/symbols/power.kicad_sym")
cp_schem_edit("${kicad}/share/kicad/template/sym-lib-table" "(version 7)"
  "(version 7)\n\t(lib (name \"power\") (type \"KiCad\") (uri \"\${KICAD10_SYMBOL_DIR}/power.kicad_sym\") (options \"\") (descr \"\"))")
cp_schem_input("${base}/input" dual-switch
  "resistor=part-evidence/records/resistor.json;switch=schematic/switch.json")
cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
  generate schematic "${base}/input/plan.json" --output "${base}/source")
cp_assert_eq("${result}" "0" "source project: ${out}")
file(MAKE_DIRECTORY "${base}/source/notes/deep")
file(WRITE "${base}/source/notes/deep/text.txt" "line 1\r\nline 2")
file(WRITE "${base}/source/notes/empty.txt" "")
# The program for the tests is small in each build. The size of the command
# itself goes past the budget for one file in a build with sanitizers.
file(COPY "${STUB_EXE}" DESTINATION "${base}/source/notes")
file(GLOB_RECURSE names RELATIVE "${base}/source" "${base}/source/*")
list(LENGTH names name_count)
math(EXPR identical "${name_count}-1")

# Run the command. The source project must not change.
function(relayout label status)
  cp_snapshot("${base}/source" before)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err result relayout ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  cp_snapshot("${base}/source" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: source project")
  cp_json_assert_eq("${out}" "copperline.relayout.v1" "${label}" schema)
  set(out "${out}" PARENT_SCOPE)
  set(result "${result}" PARENT_SCOPE)
endfunction()

function(refused label reason)
  relayout("${label}" 2 ${ARGN})
  cp_expect_error("${result}" "${out}" 2 invalid_input "${reason}" "${label}")
  cp_assert_absent("${base}/none" "${label}: output")
  cp_assert_absent("${base}/none.copperline-stage" "${label}: stage")
endfunction()

# All files except the sheet are equal, and the sheet differs in numbers only.
function(same_project output sheet label)
  file(GLOB_RECURSE others RELATIVE "${base}/${output}" "${base}/${output}/*")
  cp_assert_eq("${others}" "${names}" "${label}: files")
  foreach(name IN LISTS names)
    if(NOT name STREQUAL sheet)
      cp_assert_file_equal("${base}/source/${name}" "${base}/${output}/${name}"
        "${label}: ${name}")
    endif()
  endforeach()
  foreach(side IN ITEMS source "${output}")
    file(READ "${base}/${side}/${sheet}" text)
    string(REGEX REPLACE "\\((at|xy) [-0-9.]+ [-0-9.]+" "(\\1" text "${text}")
    string(SHA256 digest_${side} "${text}")
  endforeach()
  cp_assert_eq("${digest_${output}}" "${digest_source}"
    "${label}: text without places")
endfunction()

foreach(sheet IN ITEMS dual-switch channel filter)
  relayout("${sheet}" 0 "${base}/source" --sheet "${sheet}.kicad_sch"
    --output "${base}/new-${sheet}")
  same_project("new-${sheet}" "${sheet}.kicad_sch" "${sheet}")
  cp_json_assert_on("${out}" "${sheet}" ok)
  cp_json_assert_eq("${out}" "written" "${sheet}" status)
  cp_json_assert_eq("${out}" "${sheet}.kicad_sch" "${sheet}" sheet)
  cp_json_assert_eq("${out}" "${name_count}" "${sheet}" files total)
  cp_json_assert_eq("${out}" "1" "${sheet}" files changed)
  cp_json_assert_eq("${out}" "${identical}" "${sheet}" files identical)
  cp_json_assert_eq("${out}" "0" "${sheet}" blocks locked)
  string(JSON total GET "${out}" blocks total)
  string(JSON moved GET "${out}" blocks moved)
  if(moved EQUAL 0 OR moved GREATER total)
    cp_fail("${sheet}: ${moved} of ${total} blocks moved")
  endif()
endforeach()
cp_json_assert_eq("${out}" "electrical_rules" "limits" not_checked 0 code)

# The path of the project file, and the same bytes for the same input.
relayout("again" 0 "${base}/source/dual-switch.kicad_pro" --sheet
  channel.kicad_sch --output "${base}/again")
cp_assert_file_equal("${base}/again/channel.kicad_sch"
  "${base}/new-channel/channel.kicad_sch" "same input, same bytes")
cp_json_length("${out}" instances instances)
cp_assert_eq("${instances}" "2" "both instances of the sheet are in the report")

# A locked block keeps its places. The report counts it.
file(READ "${base}/source/channel.kicad_sch" text)
string(REGEX MATCH
  "\\(symbol[ \n\t]+\\(lib_id[^)]*\\)[ \n\t]+\\(at [^)]*\\)" place "${text}")
string(FIND "${text}" "${place}" start)
string(SUBSTRING "${text}" ${start} -1 rest)
string(REGEX MATCH "\\(uuid \"([^\"]*)\"\\)" uuid "${rest}")
set(uuid "${CMAKE_MATCH_1}")
relayout("lock" 0 "${base}/source" --sheet channel.kicad_sch --output
  "${base}/locked" --lock "${uuid}")
same_project(locked channel.kicad_sch "lock")
cp_json_assert_eq("${out}" "1" "lock" blocks locked)
file(READ "${base}/locked/channel.kicad_sch" text)
string(FIND "${text}" "${place}" at)
if(at EQUAL -1)
  cp_fail("lock: the locked symbol moved")
endif()

# One block gets a new place, and all other blocks count as locked.
file(READ "${base}/source/channel.kicad_sch" text)
string(REGEX MATCH "\\(reference \"(R[0-9]+)\"\\)" found "${text}")
set(reference "${CMAKE_MATCH_1}")
relayout("block" 0 "${base}/source" --sheet channel.kicad_sch --output
  "${base}/block" --block "${reference}")
same_project(block channel.kicad_sch "block")
string(JSON total GET "${out}" blocks total)
string(JSON locked GET "${out}" blocks locked)
if(locked EQUAL 0 OR NOT locked LESS total)
  cp_fail("block: ${locked} of ${total} blocks are locked")
endif()

# Refusals write nothing.
set(good "${base}/source" --sheet channel.kicad_sch --output "${base}/none")
refused("unknown lock" unknown_lock ${good} --lock 00000000)
refused("repeated lock" repeated_lock ${good} --lock "${uuid}" --lock "${uuid}")
refused("unknown block" unknown_reference ${good} --block R999)
refused("two blocks" usage ${good} --block R1 --block R2)
refused("unknown sheet" unknown_sheet "${base}/source" --sheet none.kicad_sch
  --output "${base}/none")
refused("no project" missing_project "${base}/empty" --sheet channel.kicad_sch
  --output "${base}/none")
refused("output exists" destination_exists "${base}/source" --sheet
  channel.kicad_sch --output "${base}/again")
refused("output in the project" invalid_destination "${base}/source" --sheet
  channel.kicad_sch --output "${base}/source/none")
refused("no parent" invalid_destination "${base}/source" --sheet
  channel.kicad_sch --output "${base}/nowhere/none")
refused("no sheet option" usage "${base}/source" --output "${base}/none")
refused("two outputs" usage ${good} --output "${base}/none")
refused("unknown option" usage ${good} --paper A3)
refused("no lock value" usage ${good} --lock)
# A board above the limit of a file. The message has the limit, the file and its size.
string(REPEAT "                                                               \n" 262145 space)
file(WRITE "${base}/source/large.kicad_pcb" "${space}")
unset(space)
file(SIZE "${base}/source/large.kicad_pcb" size)
relayout("large board" 2 ${good})
cp_assert_absent("${base}/none" "large board: output")
cp_json_assert_eq("${out}" "limit_exceeded" "large board: reason" error reason)
cp_json_assert_match("${out}" "'large.kicad_pcb' has ${size} bytes.*16777216 bytes .16 MiB. for each file"
  "large board: message" error message)
file(REMOVE "${base}/source/large.kicad_pcb")
file(MAKE_DIRECTORY "${base}/none.copperline-stage")
relayout("stage exists" 2 ${good})
cp_expect_error("${result}" "${out}" 2 invalid_input staging_exists
  "stage exists")
if(NOT IS_DIRECTORY "${base}/none.copperline-stage")
  cp_fail("the stage of another run was removed")
endif()
file(REMOVE_RECURSE "${base}/none.copperline-stage")

# Another directory at the path of the checked parent gets nothing.
file(MAKE_DIRECTORY "${base}/parent")
cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty" "COPPERLINE_TEST_PARENT_SWAP=${base}/parent-aside"
  "${FAULT_CLI}" relayout "${base}/source" --sheet channel.kicad_sch
  --output "${base}/parent/new")
cp_assert_eq("${result}" "1" "parent swap: exit (${out})")
cp_json_assert_eq("${out}" "write_failed" "parent swap" error reason)
cp_assert_match("${out}" "changed after the check" "parent swap")
foreach(directory IN ITEMS parent parent-aside)
  if(NOT IS_DIRECTORY "${base}/${directory}")
    cp_fail("parent swap: ${directory} is missing")
  endif()
  file(GLOB found "${base}/${directory}/*")
  cp_assert_eq("${found}" "" "parent swap: ${directory}")
endforeach()

# Edits of a copy: an element that cannot move, another paper, a rotation and
# all blocks locked.
function(edited label reason from to)
  file(REMOVE_RECURSE "${base}/edited")
  file(COPY "${base}/source/" DESTINATION "${base}/edited")
  cp_schem_edit("${base}/edited/channel.kicad_sch" "${from}" "${to}")
  refused("${label}" "${reason}" "${base}/edited" --sheet channel.kicad_sch
    --output "${base}/none")
endfunction()
edited("image" unsupported_object "(lib_symbols"
  "(image (at 50 50) (uuid \"x\")) (lib_symbols")
edited("graphics" unsupported_object "(lib_symbols"
  "(polyline (pts (xy 1 1) (xy 2 2)) (uuid \"x\")) (lib_symbols")
edited("paper" unsupported_paper "(paper \"A4\")" "(paper \"A5\")")
edited("damaged" sheet_malformed "(lib_symbols" "((lib_symbols")
file(READ "${base}/source/channel.kicad_sch" text)
string(REGEX MATCHALL "\n\t\t\\(uuid \"[^\"]*\"\\)" ids "${text}")
set(locks "")
list(LENGTH ids id_count)
if(id_count GREATER 64)
  list(SUBLIST ids 0 64 ids)
endif()
foreach(id IN LISTS ids)
  string(REGEX REPLACE ".*\"([^\"]*)\".*" "\\1" id "${id}")
  list(APPEND locks --lock "${id}")
endforeach()
refused("all locked" nothing_to_move ${good} ${locks})

# A link in the project is a refusal, so the copy never reads outside.
if(NOT CMAKE_HOST_WIN32)
  file(REMOVE_RECURSE "${base}/edited")
  file(COPY "${base}/source/" DESTINATION "${base}/edited")
  cp_require_symlink("${base}/input/plan.json" "${base}/edited/notes/link.json"
    "link")
  refused("link" path_escape "${base}/edited" --sheet channel.kicad_sch
    --output "${base}/none")
endif()
message(STATUS "PASS installed_relayout")
