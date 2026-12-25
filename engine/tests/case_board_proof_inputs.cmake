# The command "check board" without KiCad: files that change, inputs that it cannot
# use, and what an error names.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/board_proof_helpers.cmake")

# Another program changes a file, or makes a rules file, during the proof.
foreach(name IN ITEMS proof.kicad_pcb proof.kicad_sch proof.kicad_dru)
  fresh()
  file(WRITE "${stub}/mode.txt" "change\n")
  file(WRITE "${stub}/change.txt" "${base}/project/${name}\n")
  refused("change of ${name}" 2 project_changed)
  object("change of ${name}" "${name}")
  cp_json_assert_match("${out}" "${name}$" "change of ${name}" error message)
endforeach()

# Inputs that Copperline cannot use.
fresh()
file(REMOVE "${base}/project/proof.kicad_pro")
refused("no project" 2 missing_project)
object("no project" proof.kicad_pro)
fresh()
file(MAKE_DIRECTORY "${base}/project/proof.kicad_dru")
refused("rules directory" 2 unreadable_file)
object("rules directory" proof.kicad_dru)
fresh()
string(REPEAT "# 34567890123456789012345678901234567890123456789012345678901234\n" 16500 long)
file(WRITE "${base}/project/proof.kicad_dru" "${long}")
refused("long rules" 2 limit_exceeded)
object("long rules" proof.kicad_dru)
fresh()
file(WRITE "${base}/project/proof.kicad_dru" "(version 1)\n(rule \"copperline_canary\" (constraint track_width (min 0.2mm)))\n")
refused("name of the test rule" 2 canary_name_used)
object("name of the test rule" project/proof.kicad_dru)
fresh()
edit("${base}/project/proof.kicad_pro" "\"rules\": {" "\"rules\": [")
refused("damaged project" 2 malformed_project)
object("damaged project" proof.kicad_pro)
# KiCad 10 can have more top-level sheets. A comparison without them would not
# find a part that is missing on the board.
fresh()
edit("${base}/project/proof.kicad_pro" "\"meta\": {"
  "\"schematic\": {\"legacy\": 1, \"top_level_sheets\": [{\"filename\": \"proof.kicad_sch\", \"name\": \"Root\"}]}, \"meta\": {")
prove("root sheet" 0 pass)
foreach(entry IN ITEMS "{\"filename\": \"proof.kicad_sch\"}, {\"filename\": \"other.kicad_sch\"}"
    "{\"name\": \"Root\"}" "{\"filename\": 1}" "\"proof.kicad_sch\"")
  fresh()
  edit("${base}/project/proof.kicad_pro" "\"meta\": {"
    "\"schematic\": {\"legacy\": 1, \"top_level_sheets\": [${entry}]}, \"meta\": {")
  refused("top-level sheets ${entry}" 2 unsupported_top_level_sheet)
  object("top-level sheets ${entry}" proof.kicad_pro)
endforeach()
# KiCad looks for text variables in the drawing sheet too, so the private copy
# must have it.
foreach(entry IN ITEMS "frames/a.kicad_wks" "./frames/a.kicad_wks" "\${KIPRJMOD}/frames/a.kicad_wks")
  fresh()
  file(WRITE "${base}/project/frames/a.kicad_wks" "(kicad_wks (version 20231118))\n")
  edit("${base}/project/proof.kicad_pro" "\"meta\": {"
    "\"pcbnew\": {\"last\": {}, \"page_layout_descr_file\": \"${entry}\"}, \"meta\": {")
  file(WRITE "${stub}/needed.txt" "frames/a.kicad_wks\n")
  prove("drawing sheet ${entry}" 0 pass)
  string(JSON count LENGTH "${out}" files)
  cp_assert_eq("${count}" "4" "drawing sheet ${entry}: files")
  file(WRITE "${stub}/mode.txt" "change\n")
  file(WRITE "${stub}/change.txt" "${base}/project/frames/a.kicad_wks\n")
  refused("change of the drawing sheet" 2 project_changed)
  file(REMOVE "${base}/project/frames/a.kicad_wks" "${stub}/change.txt")
  refused("missing drawing sheet" 2 missing_file)
  object("missing drawing sheet" frames/a.kicad_wks)
endforeach()
foreach(entry IN ITEMS "" "kicad-embed://a.kicad_wks")
  fresh()
  edit("${base}/project/proof.kicad_pro" "\"meta\": {"
    "\"pcbnew\": {\"page_layout_descr_file\": \"${entry}\"}, \"meta\": {")
  prove("no drawing sheet file ${entry}" 0 pass)
endforeach()
foreach(entry IN ITEMS "\"/tmp/a.kicad_wks\"" "\"../a.kicad_wks\"" "1"
    "\"\${FRAMES}/a.kicad_wks\"" "\"C:/a.kicad_wks\"")
  fresh()
  edit("${base}/project/proof.kicad_pro" "\"meta\": {"
    "\"pcbnew\": {\"page_layout_descr_file\": ${entry}}, \"meta\": {")
  refused("drawing sheet ${entry}" 2 unsupported_drawing_sheet)
endforeach()

# KiCad uses the project beside a link, not that of the file. A path without a
# directory is not a link.
fresh()
set(directory "${base}/project")
copperline("name only" 0 proof.kicad_pcb)
set(directory "${base}/cwd")
if(NOT WIN32)
  file(CREATE_LINK "${base}/project" "${base}/linked-directory" SYMBOLIC)
  copperline("link to the directory" 0 "${base}/linked-directory/proof.kicad_pcb")
  file(MAKE_DIRECTORY "${base}/links")
  foreach(name IN ITEMS links/proof links/other project/other)
    file(CREATE_LINK "${base}/project/proof.kicad_pcb" "${base}/${name}.kicad_pcb" SYMBOLIC)
    refused("link ${name}" 2 linked_board "${base}/${name}.kicad_pcb")
    refused("earlier link ${name}" 2 linked_board "${base}/project/proof.kicad_pcb"
      --baseline "${base}/${name}.kicad_pcb")
  endforeach()
  fresh()
  file(RENAME "${base}/project/proof.kicad_pro" "${base}/project/other.kicad_pro")
  file(CREATE_LINK "${base}/project/other.kicad_pro" "${base}/project/proof.kicad_pro" SYMBOLIC)
  refused("link to the project" 2 linked_project)
  fresh()
  set(directory "${base}/links")
  refused("link in this directory" 2 linked_board proof.kicad_pcb)
  set(directory "${base}/cwd")
endif()
fresh()
file(APPEND "${base}/project/proof.kicad_pcb" ")")
refused("damaged board" 2 malformed_board)

# A project with a second sheet in a directory.
function(two_sheets)
  fresh()
  file(MAKE_DIRECTORY "${base}/project/power")
  file(COPY_FILE "${base}/project/proof.kicad_sch" "${base}/project/power/buck.kicad_sch")
  file(READ "${base}/project/proof.kicad_sch" text)
  string(REGEX REPLACE "\\)[ \t\r\n]*$" "\t(sheet (at 100 100) (size 5 5) (uuid \"77777777-0000-4000-8000-000000000001\") (property \"Sheetname\" \"Buck\" (at 0 0 0)) (property \"Sheetfile\" \"power/buck.kicad_sch\" (at 0 0 0)))\n)\n" text "${text}")
  file(WRITE "${base}/project/proof.kicad_sch" "${text}")
endfunction()

# An error says which of the two states it is about, and what is wrong there.
# Usually, the two states have files with the same names.
set(pair "${base}/project/proof.kicad_pcb" --baseline "${base}/earlier/proof.kicad_pcb")
foreach(entry IN ITEMS
    "proof.kicad_pcb|(version 20260206)|(version 20221018)|board_format_older|format 20221018"
    "proof.kicad_pcb|(version 20260206)|(version 20991231)|board_format_newer|format 20991231"
    "proof.kicad_sch|(version 20260306)|(version 20991231)|unsupported_format|another file format"
    "power/buck.kicad_sch|(version 20260306)|(version 20991231)|unsupported_format|another file format"
    "power/buck.kicad_sch|(kicad_sch|(kicad_sch (|malformed_sheet|text that is not a complete sheet"
    "proof.kicad_sch|(sheet (at 100 100)|(sheet ((at 100 100)|malformed_sheet|text that is not a complete sheet"
    "copperline-toolchain.json|{}|{|invalid_profile|a copperline-toolchain.json that cannot be used"
    "proof.kicad_sch|power/buck.kicad_sch|../buck.kicad_sch|path_escape|a file outside the permitted directory"
    "proof.kicad_pcb|(version 20260206)|(paper A4)|board_format_older|no format number")
  string(REPLACE "|" ";" entry "${entry}")
  list(GET entry 0 file)
  list(GET entry 1 from)
  list(GET entry 2 to)
  list(GET entry 3 reason)
  list(GET entry 4 found)
  set(status 4)
  if(reason MATCHES "^(malformed_sheet|path_escape|invalid_profile)$")
    set(status 2)
  endif()
  set(label "earlier ${file} ${to}")
  two_sheets()
  file(REMOVE_RECURSE "${base}/earlier")
  file(COPY "${base}/project/" DESTINATION "${base}/earlier")
  if(file STREQUAL "copperline-toolchain.json")
    file(WRITE "${base}/earlier/${file}" "{}")
  endif()
  edit("${base}/earlier/${file}" "${from}" "${to}")
  refused("${label}" "${status}" "${reason}" ${pair})
  object("${label}" "earlier/${file}")
  measured("${label}" "${found}")
endforeach()
fresh()
file(REMOVE_RECURSE "${base}/earlier")
file(COPY "${base}/project/" DESTINATION "${base}/earlier")
file(REMOVE "${base}/earlier/proof.kicad_pro")
refused("earlier state without a project" 2 missing_project ${pair})
object("earlier state without a project" earlier/proof.kicad_pro)
file(COPY "${base}/project/proof.kicad_pro" DESTINATION "${base}/earlier")
file(MAKE_DIRECTORY "${base}/earlier/proof.kicad_dru")
refused("earlier rules directory" 2 unreadable_file ${pair})
object("earlier rules directory" earlier/proof.kicad_dru)
file(REMOVE_RECURSE "${base}/earlier")

# A limit of the scan of the sheets is about the sheet that passed it.
string(REPEAT "\t(sheet (at 1 1) (size 5 5) (uuid \"77777777-0000-4000-8000-000000000002\") (property \"Sheetname\" \"S\" (at 0 0 0)) (property \"Sheetfile\" \"x.kicad_sch\" (at 0 0 0)))\n" 255 sheets)
set(nets "")
foreach(number RANGE 1 1025)
  string(APPEND nets "\t(label \"N${number}\" (at 1 1 0) (uuid \"77777777-0000-4000-8000-000000000003\"))\n")
endforeach()
string(REPEAT "s" 498 long)
string(REPLACE "x.kicad_sch" "${long}.kicad_sch" path
  "\t(sheet (at 1 1) (size 5 5) (uuid \"77777777-0000-4000-8000-000000000002\") (property \"Sheetname\" \"S\" (at 0 0 0)) (property \"Sheetfile\" \"x.kicad_sch\" (at 0 0 0)))\n")
foreach(entry IN ITEMS "proof.kicad_sch,sheets,256 sheet budget" "power/buck.kicad_sch,sheets,256 sheet budget"
    "power/buck.kicad_sch,nets,unique net budget" "power/buck.kicad_sch,path,sheet path exceeds")
  string(REPLACE "," ";" entry "${entry}")
  list(GET entry 0 file)
  list(GET entry 1 kind)
  list(GET entry 2 words)
  two_sheets()
  file(READ "${base}/project/${file}" text)
  string(REGEX REPLACE "\\)[ \t\r\n]*$" "" text "${text}")
  file(WRITE "${base}/project/${file}" "${text}${${kind}})\n")
  refused("${kind} in ${file}" 2 limit_exceeded)
  cp_json_assert_match("${out}" "${words}" "${kind} in ${file}" error message)
  object("${kind} in ${file}" "project/${file}")
endforeach()

# A directory handle does not close. The private directory is gone, so the error does
# not name it.
fresh()
start("COPPERLINE_TEST_FAIL_DIR_CLOSE=1" "${FAULT_CLI}" check board "${base}/project/proof.kicad_pcb")
cp_assert_eq("${result}" 1 "open handle: exit (${err}) ${out}")
file(GLOB left "${base}/tmp/copperline*")
cp_assert_eq("${left}" "" "open handle: temporary files")
if("${out}" MATCHES "emove the directory")
  cp_fail("open handle: a directory that is gone has a name in ${out}")
endif()

# Another program moves the private directory. The report has the first error, and
# it also says what the user must remove. The other systems refuse this move.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  fresh()
  file(WRITE "${stub}/mode.txt" "move\n")
  start("${CLI}" check board "${base}/project/proof.kicad_pcb")
  cp_assert_eq("${result}" 5 "moved directory: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" kicad_exit "moved directory: reason" error reason)
  string(JSON value GET "${out}" error recovery)
  cp_assert_match("${value}" "Also remove the directory '/[^']*/copperline-check-[^/']+' after" "moved directory")
  file(GLOB left "${base}/tmp/copperline*")
  list(LENGTH left count)
  cp_assert_eq("${count}" 1 "moved directory: temporary files")
  file(REMOVE_RECURSE ${left})

  # The other systems have a limit for the length of a path. The object still has
  # its name at the end.
  fresh()
  string(REPEAT "d" 100 part)
  set(long "${base}/earlier/${part}/${part}/${part}")
  file(MAKE_DIRECTORY "${base}/project/power")
  file(COPY "${base}/project/" DESTINATION "${long}")
  file(REMOVE "${long}/proof.kicad_pro")
  refused("long path" 2 missing_project "${base}/project/proof.kicad_pcb"
    --baseline "${long}/proof.kicad_pcb")
  object("long path" "${part}/proof.kicad_pro")
  file(REMOVE_RECURSE "${base}/earlier")
endif()
fresh()
refused("missing board" 2 missing_board "${base}/project/other.kicad_pcb")
refused("missing baseline" 2 missing_board "${base}/project/proof.kicad_pcb"
  --baseline "${base}/project/other.kicad_pcb")
object("missing baseline" other.kicad_pcb)
file(MAKE_DIRECTORY "${base}/folder.kicad_pcb")
refused("directory" 2 missing_board "${base}/folder.kicad_pcb")
refused("no board" 2 usage "${base}/project/proof.kicad_pro")
foreach(arguments IN ITEMS "--baseline" "proof.kicad_pcb;other.kicad_pcb"
    "--unknown" "proof.kicad_pcb;--baseline;--help" "proof.kicad_pcb;--from;x"
    "proof.kicad_pcb;--limit;0" "proof.kicad_pcb;--report;long"
    "proof.kicad_pcb;--baseline;proof.kicad_pro"
    "--baseline;a.kicad_pcb;--baseline;b.kicad_pcb")
  refused("arguments ${arguments}" 2 usage ${arguments})
endforeach()
set(temporary "${base}/project")
refused("temporary directory" 2 temporary_in_project)
set(temporary "${base}/tmp")

copperline("help" 0 --help)
cp_assert_match("${out}" "^Usage: copperline check board <board.kicad_pcb>" "help")
