# Copperline and KiCad save one board in turns (#62, criteria C8, L9 and B9).
# Each edit of Copperline goes through a preview, "copperline eval --apply" and
# the project transactions. The edits of a person are changes of the text that
# KiCad saved, and KiCad saves the board again after them.
include("${SCRIPTS}/test_helpers.cmake" NO_POLICY_SCOPE)
cmake_policy(SET CMP0054 NEW)
# The limits of the other cases with the real KiCad, for a busy computer.
set(CP_RUN_TIMEOUT 60)
foreach(required REAL_KICAD_CLI REAL_KICAD_SHARE BATCH_EXE CLI)
  if(NOT DEFINED ${required} OR NOT EXISTS "${${required}}")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

set(base "${WORK}/save")
set(project "${base}/amp")
set(board "${project}/amp.kicad_pcb")
set(prefix "c0b0a1d0-0000-4000-8000-0000000000")
set(track "${prefix}7a")
set(note "dddddddd-0000-4000-8000-00000000000")
cp_make_empty("${base}")
cp_make_empty("${base}/home")
cp_make_empty("${project}")

function(run label status)
  cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env "HOME=${base}/home"
    "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home"
    "TMPDIR=${base}/home" "LC_ALL=C" "KICAD_CLI=${REAL_KICAD_CLI}"
    "KICAD_SHARE=${REAL_KICAD_SHARE}" "COPPERLINE_KICAD_TIMEOUT_MS=25000" ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label} (${out}${err})")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(kicad_save)
  run("KiCad saves the board" 0 "${REAL_KICAD_CLI}" pcb upgrade --force "${board}")
endfunction()

# A person changes one text of the board in KiCad.
function(person from to)
  file(READ "${board}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("The board has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  cp_write_text("${board}" "${text}")
  kicad_save()
endfunction()

function(has text label)
  file(READ "${board}" found)
  string(FIND "${found}" "${text}" at)
  if(at EQUAL -1)
    cp_fail("${label}: ${text}")
  endif()
endfunction()

function(preview label status)
  list(JOIN ARGN "\n" text)
  file(WRITE "${base}/edits.txt" "${text}\n")
  run("${label}" "${status}" "${BATCH_EXE}" save amp amp edits.txt kicad)
  string(STRIP "${out}" digest)
  set(digest "${digest}" PARENT_SCOPE)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Copperline changes the board. The next save by KiCad keeps every object.
function(copperline_edit label)
  preview("${label}" 0 ${ARGN})
  run("${label}: apply" 0 "${CLI}" eval amp --apply "${digest}")
  cp_json_assert_eq("${out}" "applied" "${label}: state" state)
  cp_assert_file_equal("${board}" "${project}.copperline-preview/project/amp.kicad_pcb"
    "${label}: board")
  file(COPY_FILE "${board}" "${base}/written.kicad_pcb")
  kicad_save()
  run("${label}: KiCad keeps the objects" 0 "${BATCH_EXE}" compare written.kicad_pcb "${board}")
  if(NOT out MATCHES "objects ([0-9]+) different 0" OR CMAKE_MATCH_1 LESS 5)
    cp_fail("${label}: no objects were compared: ${out}")
  endif()
  set(digest "${digest}" PARENT_SCOPE)
endfunction()

file(WRITE "${project}/amp.kicad_pro"
    "{\"board\": {\"design_settings\": {\"rules\": {\"min_clearance\": 0.1}}}, \"meta\": {\"version\": 3}}\n")
file(WRITE "${project}/amp.kicad_sch"
  "(kicad_sch (version 20260306) (generator \"x\") (uuid \"11111111-1111-4111-8111-111111111111\"))\n")
file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb" "${board}")
kicad_save()

# 1. Copperline makes three objects. The person moves the note, writes in it, and
# locks the track.
copperline_edit("first edit" "label ${note}1 F.SilkS - 0.15 1 0 150 150 first note"
  "segment ${note}2 F.Cu GND 0.25 150 160 155 160" "segment ${note}3 F.Cu GND 0.25 150 170 155 170")
person("(gr_text \"first note\"\n\t\t(at 150 150 0)" "(gr_text \"changed by a person\"\n\t\t(at 151 152 0)")
person("(start 150 160)\n\t\t(end 155 160)" "(start 150 161)\n\t\t(end 155 161)\n\t\t(locked yes)")

# 2. The locked track does not move, and the reply names it.
file(SHA256 "${board}" before)
preview("move of a locked track" 1 "move ${note}2 1 0")
cp_assert_match("${out}" "^refused object_locked:" "locked track")
file(SHA256 "${board}" after)
cp_assert_eq("${after}" "${before}" "a refused edit changes nothing")

# 3. The next edit keeps the work of the person.
copperline_edit("second edit" "move ${note}3 0 1" "delete ${track}")
has("(gr_text \"changed by a person\"\n\t\t(at 151 152 0)" "the note of the person")
has("(start 150 161)" "the track of the person")
has("(start 150 171)" "the track of Copperline")

# After the apply, the difference has the changes of the person and not those of
# Copperline. KiCad can write the zones in another order.
run("difference after the save of KiCad" 0 "${BATCH_EXE}" difference amp)
cp_assert_match("${out}" "^layout [01]\napplied 1\n$" "no difference after the apply")
person("(gr_text \"changed by a person\"" "(gr_text \"changed two times\"")
run("second apply" 4 "${CLI}" eval amp --apply "${digest}")
cp_json_assert_eq("${out}" "stale_preview" "second apply" error reason)
run("difference after the apply" 0 "${BATCH_EXE}" difference amp)
cp_assert_eq("${out}" "changed gr_text ${note}1\nlayout 0\napplied 1\n" "difference after the apply")
person("(gr_text \"changed two times\"" "(gr_text \"changed by a person\"")

# 4. The person changes the board after the preview. The apply is refused, and
# the difference has only the change of the person.
preview("third edit" 0 "move ${note}3 0 1" "limit min_clearance 0.15")
person("(gr_text \"changed by a person\"" "(gr_text \"again\"")
file(SHA256 "${board}" before)
run("stale apply" 4 "${CLI}" eval amp --apply "${digest}")
cp_json_assert_eq("${out}" "stale_preview" "stale apply" error reason)
file(SHA256 "${board}" after)
cp_assert_eq("${after}" "${before}" "a stale preview changes nothing")
run("difference" 0 "${BATCH_EXE}" difference amp)
cp_assert_eq("${out}" "changed gr_text ${note}1\nlayout 0\napplied 0\n" "difference")

# 5. A board with the line endings of Windows keeps them.
file(READ "${board}" text)
cp_write_crlf("${board}" "${text}")
file(READ "${board}" old HEX)
preview("edit with CR LF" 0 "move ${note}3 0 1")
run("apply with CR LF" 0 "${CLI}" eval amp --apply "${digest}")
string(JSON checkpoint GET "${out}" checkpoint)
file(READ "${board}" new HEX)
string(REGEX REPLACE "(..)" "\\1 " new "${new}")
string(REPLACE "0d 0a " "" lone "${new}")
if(new STREQUAL lone OR lone MATCHES "(^| )(0a|0d) ")
  cp_fail("The board does not have only CR LF.")
endif()

# KiCad saves the board with the line endings of its system. No object changed.
file(COPY_FILE "${board}" "${base}/applied.kicad_pcb")
kicad_save()
run("difference after other line endings" 0 "${BATCH_EXE}" difference amp)
cp_assert_match("${out}" "^layout [01]\napplied 1\n$" "difference after other line endings")
file(COPY_FILE "${base}/applied.kicad_pcb" "${board}")

# 6. The undo gives the exact bytes from before the edit.
run("show the checkpoint" 0 "${CLI}" tx amp --checkpoint "${checkpoint}")
string(JSON digest GET "${out}" transaction digest)
run("undo" 0 "${CLI}" tx amp --checkpoint "${checkpoint}" --recover "${digest}")
file(READ "${board}" new HEX)
cp_assert_eq("${new}" "${old}" "undo")
kicad_save()
copperline_edit("edit after the undo" "move ${note}3 0 2")
has("(start 150 173)" "the last edit")

# 7. The command of the engine makes the same kind of preview. The footprint comes
# from the libraries of KiCad, and KiCad keeps each object.
run("inspect" 0 "${CLI}" inspect "${board}")
string(JSON hash GET "${out}" board hash)
cp_write_text("${base}/edits.json" "[
{\"edit\": \"unlock\", \"uuid\": \"${prefix}47\"},
{\"edit\": \"replace_footprint\", \"uuid\": \"${prefix}47\", \"library\": \"Resistor_SMD:R_0603_1608Metric\"},
{\"edit\": \"rotate\", \"uuid\": \"${prefix}47\", \"by_deg\": 90},
{\"edit\": \"create\", \"type\": \"via\", \"points_nm\": [[150000000, 180000000]], \"size_nm\": 600000, \"drill_nm\": 300000, \"net\": \"GND\"},
{\"edit\": \"create\", \"type\": \"zone\", \"uuid\": \"${note}4\", \"points_nm\": [[150000000, 180000000], [160000000, 180000000], [160000000, 190000000]], \"layer\": \"F.Cu\", \"last_layer\": \"B.Cu\", \"net\": \"GND\", \"name\": \"new\"}
]\n")
run("the preview of the command" 0 "${CLI}" eval "${board}" --base "${hash}" --edits edits.json)
cp_json_assert_eq("${out}" "2" "a via and a zone" counts created)
string(JSON digest GET "${out}" digest)
run("the apply of the command" 0 "${CLI}" eval amp --apply "${digest}")
file(COPY_FILE "${board}" "${base}/written.kicad_pcb")
kicad_save()
run("KiCad keeps the objects of the command" 0 "${BATCH_EXE}" compare written.kicad_pcb "${board}")
cp_assert_match("${out}" "objects [0-9]+ different 0" "KiCad keeps the objects of the command")
has("Resistor_SMD:R_0603_1608Metric" "the footprint of the library")
run("no change since the apply" 0 "${CLI}" eval "${board}" --compare "${project}.copperline-preview")
cp_json_assert_eq("${out}" "0" "no change since the apply" changes total)

# KiCad writes the points of the first footprint in another order, and the polygons
# of the second one with fewer lines.
foreach(library IN ITEMS "LED_THT:LED_D5.0mm_Horizontal_O1.27mm_Z3.0mm_Clear"
    "Crystal:Crystal_SMD_MicroCrystal_CC1V-T1A-2Pin_8.0x3.7mm_HandSoldering")
  run("inspect" 0 "${CLI}" inspect "${board}")
  string(JSON hash GET "${out}" board hash)
  run("replace with ${library}" 0 "${CLI}" eval "${board}" --base "${hash}"
    --edit "{\"edit\": \"replace_footprint\", \"uuid\": \"${prefix}47\", \"library\": \"${library}\"}")
  string(JSON digest GET "${out}" digest)
  run("the apply of ${library}" 0 "${CLI}" eval amp --apply "${digest}")
  kicad_save()
  has("${library}" "the new footprint")
  run("no change since ${library}" 0 "${CLI}" eval "${board}" --compare "${project}.copperline-preview")
  cp_json_assert_eq("${out}" "0" "no change since ${library}: ${out}" changes total)
endforeach()
