# The command "check board" without KiCad. A stub gives a report that KiCad
# 10.0.9 wrote for the same board. The case changes one answer or one input at a
# time.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/test_helpers.cmake")
set(base "${WORK}/board-proof")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp")
set(STUB_EXE "${PROOF_STUB}")
cp_install_stub("${base}/stub" "10.0.9" "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
set(stub "${base}/stub/bin")
set(temporary "${base}/tmp")

# A new project and the first answers of the stub.
function(fresh)
  file(REMOVE_RECURSE "${base}/project" "${stub}/answers")
  file(REMOVE "${stub}/mode.txt" "${stub}/change.txt" "${stub}/needed.txt"
    "${stub}/table.txt" "${stub}/args.txt")
  foreach(type IN ITEMS kicad_pcb kicad_pro kicad_sch)
    file(COPY "${FIXTURES}/board-proof/proof.${type}" DESTINATION "${base}/project")
  endforeach()
  file(COPY "${FIXTURES}/board-proof/answers" DESTINATION "${stub}")
endfunction()

function(edit file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("${file} has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${file}" "${text}")
endfunction()

# Run the command. It never changes the project, and it removes its private
# directory.
set(directory "${base}/cwd")
macro(start)
  cp_run("${directory}" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty" "TMPDIR=${temporary}"
    "TMP=${temporary}" "TEMP=${temporary}"
    "KICAD_CLI=${stub}/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad" ${ARGN})
endmacro()
function(copperline label status)
  cp_snapshot("${base}/project" before)
  start("${CLI}" check board ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  cp_snapshot("${base}/project" after)
  if(NOT EXISTS "${stub}/change.txt")
    cp_assert_eq("${after}" "${before}" "${label}: the project does not change")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(prove label status verdict)
  copperline("${label}" "${status}" "${base}/project/proof.kicad_pcb" ${ARGN})
  cp_json_assert_eq("${out}" "copperline.board-proof.v1" "${label}: schema" schema)
  cp_json_assert_eq("${out}" "kicad" "${label}: label of the proof" proof)
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A proof that did not end has no result.
function(refused label status reason)
  if(ARGN)
    copperline("${label}" "${status}" ${ARGN})
  else()
    copperline("${label}" "${status}" "${base}/project/proof.kicad_pcb")
  endif()
  cp_json_assert_eq("${out}" "not_checked" "${label}: verdict" verdict)
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_eq("${out}" "${status}" "${label}: code" error code)
  cp_json_type(kind error "${out}" checks)
  cp_assert_eq("${kind}" "checks-NOTFOUND" "${label}: no checks")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The number of checks that the stub did, and their arguments.
function(checks_done label count)
  file(STRINGS "${stub}/args.txt" lines)
  list(LENGTH lines got)
  cp_assert_eq("${got}" "${count}" "${label}: number of KiCad checks")
  set(lines "${lines}" PARENT_SCOPE)
endfunction()

fresh()
prove("correct" 0 pass)
checks_done("correct" 2)
set(common "^pcb drc --severity-all --format=json --schematic-parity --all-track-errors -o [^ ]*[/\\]")
list(GET lines 0 first)
cp_assert_match("${first}" "${common}saved-board.json [^ ]*[/\\]saved[/\\]proof.kicad_pcb --refill-zones --save-board$"
  "first check")
list(GET lines 1 second)
cp_assert_match("${second}" "${common}limits-board.json [^ ]*[/\\]limits[/\\]proof.kicad_pcb$"
  "second check")
string(JSON count LENGTH "${out}" files)
cp_assert_eq("${count}" "3" "files")
foreach(i RANGE 2)
  string(JSON name GET "${out}" files ${i} file)
  string(JSON hash GET "${out}" files ${i} sha256)
  file(SHA256 "${base}/project/${name}" expected)
  cp_assert_eq("${hash}" "${expected}" "SHA-256 of ${name}")
endforeach()

# A weaker rule at the end needs the third check. The rules are in the result.
fresh()
set(rules "(version 1)\n(rule \"wide\" (constraint track_width (min 0.2mm)))\n(rule \"narrow\" (constraint track_width (min 0.1mm)))\n")
file(WRITE "${base}/project/proof.kicad_dru" "${rules}")
prove("weaker rule" 0 pass)
checks_done("weaker rule" 3)
cp_json_assert_eq("${out}" "proof.kicad_dru" "weaker rule: file" rules)
cp_json_assert_on("${out}" "weaker rule: third check" runs strictest)

# The earlier state has other findings. The verdict is that of the board.
fresh()
file(READ "${stub}/answers/report.json" report)
foreach(run IN ITEMS saved limits)
  file(WRITE "${stub}/answers/${run}-earlier.json" "${report}")
endforeach()
set(finding "\"violations\": [\n{\"description\": \"Track width\", \"items\": [{\"description\": \"Track\", \"pos\": {\"x\": 10.0, \"y\": 9.0}, \"uuid\": \"44444444-0000-4000-8000-000000000200\"}], \"severity\": \"error\", \"type\": \"track_width\"},")
edit("${stub}/answers/report.json" "\"violations\": [" "${finding}")
file(COPY "${base}/project/" DESTINATION "${base}/earlier")
prove("new violation" 3 fail --baseline "${base}/earlier/proof.kicad_pcb")
checks_done("new violation" 4)
cp_json_assert_eq("${out}" "1" "new violation: new" comparison new)
cp_json_assert_eq("${out}" "0" "new violation: resolved" comparison resolved)
cp_json_assert_on("${out}" "new violation: complete" comparison complete)
cp_json_assert_off("${out}" "new violation: no release" comparison authorizes_release)
cp_json_assert_eq("${out}" "violations" "new violation: problem" problems 0 code)

# The rules of the board decide, also if the other state has other rules.
fresh()
file(COPY "${base}/project/" DESTINATION "${base}/other")
file(WRITE "${base}/other/proof.kicad_dru"
  "(version 1)\n(rule \"width\" (constraint track_width (min 0.1mm+0.1mm)))\n")
prove("rules of the earlier state" 0 pass --baseline "${base}/other/proof.kicad_pcb")
file(COPY "${base}/project/" DESTINATION "${base}/plain")
file(COPY_FILE "${base}/other/proof.kicad_dru" "${base}/project/proof.kicad_dru")
prove("rules of the board" 3 not_checked --baseline "${base}/plain/proof.kicad_pcb")
cp_json_assert_eq("${out}" "rule_order" "rules of the board: problem" problems 0 code)

# The value of these texts is different in the private copy.
fresh()
edit("${base}/project/proof.kicad_pro" "\"meta\": {"
  "\"text_variables\": {\"REV\": \"\${VCSHASH}\"}, \"meta\": {")
prove("git revision in a variable" 3 not_checked)
cp_json_assert_eq("${out}" "place_text" "git revision in a variable: problem" problems 0 code)

# KiCad gives no finding for a variable that only the environment has.
fresh()
edit("${base}/project/proof.kicad_pro" "\"meta\": {"
  "\"text_variables\": {\"REV\": \"\${TEMP}\"}, \"meta\": {")
prove("variable of the environment" 3 not_checked)
cp_json_assert_eq("${out}" "environment_variable" "variable of the environment: problem" problems 0 code)
cp_json_assert_eq("${out}" "TEMP" "variable of the environment: name" problems 0 subject)
edit("${base}/project/proof.kicad_pro" "\"REV\": "
  "\"TEMP\": \"85 C\", \"REV\": ")
prove("variable of the project" 0 pass)

# KiCad does no comparison without a schematic.
fresh()
file(REMOVE "${base}/project/proof.kicad_sch")
file(READ "${stub}/answers/report.json" report)
string(JSON report SET "${report}" schematic_parity "[]")
file(WRITE "${stub}/answers/report.json" "${report}")
prove("no schematic" 3 not_checked)
cp_json_assert_eq("${out}" "parity_not_run" "no schematic: problem" problems 0 code)

# A sheet in a directory, which two sheet symbols use, and a library in the
# project. The private copy uses the library of the original project.
fresh()
file(MAKE_DIRECTORY "${base}/project/power/deep")
file(COPY_FILE "${FIXTURES}/board-proof/proof.kicad_sch"
  "${base}/project/power/deep/stage.kicad_sch")
set(sheets "")
foreach(number IN ITEMS 1 2)
  string(APPEND sheets "\t(sheet (at ${number}0 100) (size 5 5) (uuid \"77777777-0000-4000-8000-00000000000${number}\") (property \"Sheetname\" \"S${number}\" (at 0 0 0)) (property \"Sheetfile\" \"power/deep/stage.kicad_sch\" (at 0 0 0)))\n")
endforeach()
file(READ "${base}/project/proof.kicad_sch" text)
string(REGEX REPLACE "\\)[\r\n]*$" "" text "${text}")
file(WRITE "${base}/with-sheets.kicad_sch" "${text}${sheets})\n")
# Another program adds the sheets after Copperline looked for them. KiCad gives no
# message for a sheet file that is missing.
start("${PROOF_RACE}" "${base}/project/proof.kicad_pcb"
  "${base}/with-sheets.kicad_sch" "${base}/project/proof.kicad_sch")
cp_assert_eq("${result} ${out}${err}" "0 2 project_changed" "sheet during the copy")
start("${PROOF_RACE}" "${base}/project/proof.kicad_pcb"
  "${base}/with-sheets.kicad_sch" "${base}/project/proof.kicad_sch")
cp_assert_eq("${result} ${out}${err}" "0 0 " "the same sheets during the copy")
file(WRITE "${base}/project/fp-lib-table"
  "(fp_lib_table (lib (name \"proof\") (type \"KiCad\") (uri \"\${KIPRJMOD}/proof.pretty\") (options \"\") (descr \"\")) (lib (name \"old\") (type \"KiCad\") (uri \"$(KIPRJMOD)/other\") (options \"\") (descr \"\")))\n")
file(WRITE "${stub}/needed.txt" "power/deep/stage.kicad_sch\n")
prove("sheets and libraries" 0 pass)
string(JSON count LENGTH "${out}" files)
cp_assert_eq("${count}" "5" "sheets and libraries: files")
file(READ "${stub}/table.txt" table)
cp_assert_match("${table}" "\\(uri \"[^\"$]*[/\\]project/proof.pretty\"\\).*\\(uri \"[^\"$]*[/\\]project/other\"\\)"
  "library table")
# A path without quotes, a table in the table, and a table that does not end.
set(row "(lib (name \"proof\") (type \"KiCad\") (uri \"\${KIPRJMOD}/proof.pretty\") (options \"\") (descr \"\"))")
foreach(change IN ITEMS "\"\${KIPRJMOD}/proof.pretty\",\${KIPRJMOD}/proof.pretty"
    "{KIPRJMOD},KIPRJMOD" "{KIPRJMOD}/proof.pretty\",{KIPRJMOD}/%KIPRJMOD%\""
    "\"KiCad\",\"Table\"" "\"KiCad\",Table" "(descr \"\")),(descr \"\")" "\"proof\",\"proof")
  string(REPLACE "," ";" change "${change}")
  list(GET change 0 from)
  list(GET change 1 to)
  string(REPLACE "${from}" "${to}" bad "${row}")
  file(WRITE "${base}/project/fp-lib-table" "(fp_lib_table ${bad})\n")
  refused("library table ${to}" 2 unsupported_library_table)
endforeach()
file(WRITE "${base}/project/fp-lib-table"
  "(fp_lib_table (lib (name \"Table\") (type \"KiCad\") (uri proof.pretty) (options \"\") (descr \"Table\")))\n")
prove("library table" 0 pass)
file(REMOVE "${base}/project/power/deep/stage.kicad_sch")
copperline("missing sheet" 2 "${base}/project/proof.kicad_pcb")

# KiCad does not give an answer that a proof can use.
foreach(pair IN ITEMS "fail,5,kicad_exit" "silent,5,kicad_no_output"
    "damage,2,malformed_board")
  string(REPLACE "," ";" pair "${pair}")
  list(GET pair 0 mode)
  list(GET pair 1 status)
  list(GET pair 2 reason)
  fresh()
  file(WRITE "${stub}/mode.txt" "${mode}\n")
  refused("KiCad: ${mode}" "${status}" "${reason}")
endforeach()
foreach(name IN ITEMS limits-board strictest-board saved-earlier)
  fresh()
  file(WRITE "${base}/project/proof.kicad_dru" "${rules}")
  file(WRITE "${stub}/answers/${name}.json" "{}\n")
  refused("answer ${name}" 5 drc_invalid "${base}/project/proof.kicad_pcb"
    --baseline "${base}/project/proof.kicad_pcb")
endforeach()

# A private copy is not complete, for example because the disk is full.
if(NOT WIN32)
  fresh()
  # A coverage build writes its measurement to a file too, and it is not complete.
  file(WRITE "${base}/small.sh" "LLVM_PROFILE_FILE=/dev/null\nexport LLVM_PROFILE_FILE\ntrap '' XFSZ\nulimit -f 1\nexec \"$@\"\n")
  start(/bin/sh "${base}/small.sh" "${CLI}" check board "${base}/project/proof.kicad_pcb")
  cp_assert_eq("${result}" "1" "full disk: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" "write_failed" "full disk" error reason)
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "full disk: temporary files")
endif()

# Another program changes a file, or makes a rules file, during the proof.
foreach(name IN ITEMS proof.kicad_pcb proof.kicad_sch proof.kicad_dru)
  fresh()
  file(WRITE "${stub}/mode.txt" "change\n")
  file(WRITE "${stub}/change.txt" "${base}/project/${name}\n")
  refused("change of ${name}" 2 project_changed)
  cp_json_assert_match("${out}" "${name}$" "change of ${name}" error message)
endforeach()

# Inputs that Copperline cannot use.
fresh()
file(REMOVE "${base}/project/proof.kicad_pro")
refused("no project" 2 missing_project)
fresh()
file(MAKE_DIRECTORY "${base}/project/proof.kicad_dru")
refused("rules directory" 2 unreadable_file)
fresh()
string(REPEAT "# 34567890123456789012345678901234567890123456789012345678901234\n" 16500 long)
file(WRITE "${base}/project/proof.kicad_dru" "${long}")
refused("long rules" 2 limit_exceeded)
fresh()
file(WRITE "${base}/project/proof.kicad_dru" "(version 1)\n(rule \"copperline_canary\" (constraint track_width (min 0.2mm)))\n")
refused("name of the test rule" 2 canary_name_used)
fresh()
edit("${base}/project/proof.kicad_pro" "\"rules\": {" "\"rules\": [")
copperline("damaged project" 2 "${base}/project/proof.kicad_pcb")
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
refused("missing board" 2 missing_board "${base}/project/other.kicad_pcb")
refused("missing baseline" 2 missing_board "${base}/project/proof.kicad_pcb"
  --baseline "${base}/project/other.kicad_pcb")
refused("directory" 2 missing_board "${base}/project")
refused("no board" 2 invalid_board_path "${base}/project/proof.kicad_pro")
foreach(arguments IN ITEMS "--baseline" "proof.kicad_pcb;other.kicad_pcb"
    "--unknown" "proof.kicad_pcb;--baseline;--help"
    "--baseline;a.kicad_pcb;--baseline;b.kicad_pcb")
  refused("arguments ${arguments}" 2 usage ${arguments})
endforeach()
set(temporary "${base}/project")
refused("temporary directory" 2 temporary_in_project)
set(temporary "${base}/tmp")

copperline("help" 0 --help)
cp_assert_match("${out}" "^Usage: copperline check board <board.kicad_pcb>" "help")
