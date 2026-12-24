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
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)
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

# The complete record.
function(prove label status verdict)
  copperline("${label}" "${status}" "${base}/project/proof.kicad_pcb" --report full ${ARGN})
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
  cp_json_assert_eq("${out}" "copperline.board-proof-report.v1" "${label}: schema" schema)
  cp_json_assert_off("${out}" "${label}" ok)
  # Each member has a value (L6).
  foreach(member IN ITEMS category check object measured limit message recovery)
    cp_json_assert_type("${out}" STRING "${label}" error "${member}")
    string(JSON value GET "${out}" error "${member}")
    if(value STREQUAL "" OR value STREQUAL "none" OR value STREQUAL "internal")
      cp_fail("${label}: '${member}' has no value in ${out}")
    endif()
  endforeach()
  cp_json_type(kind error "${out}" checks)
  cp_assert_eq("${kind}" "checks-NOTFOUND" "${label}: no checks")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The object of the last error, as the end of a path.
function(object label name)
  string(JSON value GET "${out}" error object)
  if(NOT value MATCHES "(^|/)${name}$")
    cp_fail("${label}: the object is ${value}, not ${name}")
  endif()
endfunction()

# What the last error measured.
function(measured label text)
  cp_json_assert_eq("${out}" "${text}" "${label}: measured" error measured)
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

# The short report has the same facts in pages. What blocks a release is first.
set(board "${base}/project/proof.kicad_pcb")
set(earlier "${base}/earlier/proof.kicad_pcb")
file(READ "${stub}/answers/report.json" report)
set(warnings "")
foreach(number RANGE 100 130)
  string(APPEND warnings "\n{\"description\": \"Text \\u202e ${number}\", \"items\": [{\"description\": \"Text\", \"pos\": {\"x\": 1.0, \"y\": 2.0}, \"uuid\": \"44444444-0000-4000-8000-000000000${number}\"}], \"severity\": \"warning\", \"type\": \"silk_overlap\"},")
endforeach()
file(READ "${stub}/answers/saved-earlier.json" old)
string(REPLACE "\"violations\": [" "\"violations\": [${warnings}" old "${old}")
file(WRITE "${stub}/answers/saved-earlier.json" "${old}")
copperline("short report" 3 "${board}" --baseline "${earlier}")
cp_json_assert_eq("${out}" "copperline.board-proof-report.v1" "short report: schema" schema)
cp_json_assert_off("${out}" "short report" ok)
cp_json_assert_eq("${out}" "fail" "short report: verdict" verdict)
cp_json_assert_eq("${out}" "10.0.9" "short report: KiCad" kicad_version)
cp_json_assert_eq("${out}" "1" "short report: checks" checks failed)
cp_json_assert_eq("${out}" "31" "short report: resolved" comparison resolved)
cp_json_assert_off("${out}" "short report: no release" comparison authorizes_release)
string(LENGTH "${out}" length)
if(length GREATER 3000)
  cp_fail("The short report has ${length} bytes")
endif()
set(kinds "")
set(objects "")
set(from 0)
while(NOT from STREQUAL "")
  copperline("page from ${from}" 3 "${board}" --baseline "${earlier}" --from ${from} --limit 20)
  string(JSON count LENGTH "${out}" findings items)
  if(count LESS 1 OR count GREATER 20)
    cp_fail("The page from ${from} has ${count} entries")
  endif()
  math(EXPR last "${count} - 1")
  foreach(i RANGE ${last})
    string(JSON kind GET "${out}" findings items ${i} kind)
    list(APPEND kinds "${kind}")
    if(kind STREQUAL "earlier_violation")
      string(JSON uuid GET "${out}" findings items ${i} objects 0)
      list(APPEND objects "${uuid}")
      cp_json_assert_eq("${out}" "resolved" "earlier violation" findings items ${i} change)
    endif()
  endforeach()
  string(JSON total GET "${out}" findings total)
  string(JSON type TYPE "${out}" findings next)
  set(from "")
  if(NOT type STREQUAL "NULL")
    string(JSON from GET "${out}" findings next)
  endif()
endwhile()
list(LENGTH kinds count)
cp_assert_eq("${count}" "${total}" "each finding one time")
list(GET kinds 0 1 first)
cp_assert_eq("${first}" "problem;violation" "what blocks a release is first")
list(LENGTH objects count)
list(REMOVE_DUPLICATES objects)
list(LENGTH objects different)
cp_assert_eq("${count},${different}" "31,31" "earlier findings")
# A letter that changes the direction of the text stays an escape.
cp_assert_match("${out}" "Text .u202e 1" "a text of KiCad")
copperline("page after the end" 3 "${board}" --from 1000)
string(JSON count LENGTH "${out}" findings items)
cp_assert_eq("${count}" "0" "page after the end")

# Many calls in one process give the same reports as one process for each call. The
# storage of a call has the bytes of the call before it.
set(all "")
set(wanted "")
foreach(options IN ITEMS "--baseline|${earlier}" "--baseline|${earlier}|--from|3|--limit|5"
    "" "--baseline|${base}/other.kicad_pcb" "--from|x" "" "--report|full")
  string(REPLACE "|" ";" options "${options}")
  list(APPEND all check board "${board}" ${options} --then)
  start("${CLI}" check board "${board}" ${options})
  string(APPEND wanted "${out}")
endforeach()
start("${PROOF_RACE}" calls ${all})
cp_assert_eq("${out}" "${wanted}" "calls in one process")

# The MCP server gives the same report. The call can need more than two seconds, and
# the client then asks for the result.
get_filename_component(MCP_ROOT "${base}" REALPATH)
file(RELATIVE_PATH small "${base}" "${board}")
start("${CLI}" check board "${MCP_ROOT}/${small}")
string(STRIP "${out}" expected)
set(MCP_ENVIRONMENT "TMPDIR=${temporary}" "TMP=${temporary}" "TEMP=${temporary}"
  "KICAD_CLI=${stub}/kicad-cli${EXE_SUFFIX}" "KICAD_SHARE=${base}/stub/share/kicad")
mcp_call(line 1 prove_board "{\"board\":\"${small}\"}")
mcp_agent("" prove_board "${line}\n")
string(JSON text GET "${answer}" result content 0 text)
cp_assert_eq("${text}" "${expected}" "server: report")
file(GLOB left "${base}/tmp/copperline*")
cp_assert_eq("${left}" "" "server: temporary files")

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
  object("library table ${to}" fp-lib-table)
endforeach()
file(WRITE "${base}/project/fp-lib-table"
  "(fp_lib_table (lib (name \"Table\") (type \"KiCad\") (uri proof.pretty) (options \"\") (descr \"Table\")))\n")
prove("library table" 0 pass)
file(REMOVE "${base}/project/power/deep/stage.kicad_sch")
refused("missing sheet" 2 missing_sheet)
object("missing sheet" project/power/deep/stage.kicad_sch)

# KiCad does not give an answer that a proof can use.
foreach(pair IN ITEMS "fail,5,kicad_exit" "silent,5,kicad_no_output"
    "damage,5,saved_board")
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

# A request to stop, during a check of KiCad and between two steps. No private file
# stays, and a stopped proof is never a pass.
if(NOT WIN32)
  fresh()
  file(WRITE "${stub}/mode.txt" "wait\n")
  file(WRITE "${base}/stop.sh" "started=$1\nshift\n\"$@\" &\nchild=$!\nwhile [ ! -s \"$started\" ] && kill -0 $child; do sleep 0.05; done\nkill -TERM $child\nwait $child\n")
  start(/bin/sh "${base}/stop.sh" "${stub}/args.txt" "${CLI}" check board
    "${base}/project/proof.kicad_pcb")
  cp_assert_eq("${result}" "6" "stop during KiCad: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" "stopped" "stop during KiCad" error reason)
  cp_json_assert_eq("${out}" "not_checked" "stop during KiCad" verdict)
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "stop during KiCad: temporary files")
endif()
# No file caused this error, so it names the board and no line in it.
foreach(moment IN ITEMS tool files board)
  fresh()
  set(label "stop at the moment ${moment}")
  string(REPEAT "\t(gr_line (start 1 1) (end 2 2) (stroke (width 0.1) (type solid)) (layer \"F.Fab\") (uuid \"88888888-0000-4000-8000-000000000001\"))\n" 1500 lines)
  file(READ "${base}/project/proof.kicad_pcb" text)
  string(REGEX REPLACE "\\)[ \t\r\n]*$" "" text "${text}")
  file(WRITE "${base}/project/proof.kicad_pcb" "${text}${lines})\n")
  start("${PROOF_RACE}" ${moment} check board "${base}/project/proof.kicad_pcb")
  cp_assert_eq("${result}" "6" "${label}: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" "stopped" "${label}" error reason)
  cp_json_assert_eq("${out}" "not_checked" "${label}" verdict)
  object("${label}" project/proof.kicad_pcb)
  cp_json_type(kind missing "${out}" error line)
  cp_assert_eq("${kind}" "error-line-NOTFOUND" "${label}: no line")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  if(EXISTS "${stub}/args.txt")
    cp_fail("${label}: KiCad started after the request")
  endif()
endforeach()
# The user cannot correct this error with KiCad.
fresh()
start("${PROOF_RACE}" saved check board "${base}/project/proof.kicad_pcb")
cp_assert_eq("${result}" "7" "no memory: exit (${err}) ${out}")
cp_json_assert_eq("${out}" "out_of_memory" "no memory" error reason)
file(GLOB left "${base}/tmp/copperline*")
cp_assert_eq("${left}" "" "no memory: temporary files")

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
  fresh()
  file(MAKE_DIRECTORY "${base}/project/power")
  file(COPY_FILE "${base}/project/proof.kicad_sch" "${base}/project/power/buck.kicad_sch")
  file(READ "${base}/project/proof.kicad_sch" text)
  string(REGEX REPLACE "\\)[ \t\r\n]*$" "\t(sheet (at 100 100) (size 5 5) (uuid \"77777777-0000-4000-8000-000000000001\") (property \"Sheetname\" \"Buck\" (at 0 0 0)) (property \"Sheetfile\" \"power/buck.kicad_sch\" (at 0 0 0)))\n)\n" text "${text}")
  file(WRITE "${base}/project/proof.kicad_sch" "${text}")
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

# Another program moves the private directory. The report has the first error, and
# it also says what the user must remove. The other systems refuse this move.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  fresh()
  file(WRITE "${stub}/mode.txt" "move\n")
  start("${CLI}" check board "${base}/project/proof.kicad_pcb")
  cp_assert_eq("${result}" 5 "moved directory: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" kicad_exit "moved directory: reason" error reason)
  string(JSON value GET "${out}" error recovery)
  cp_assert_match("${value}" "Also remove the directory copperline-check-" "moved directory")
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
