# The published copy must be the planned copy. Change the source between
# planning and copying, damage the staged copy before it is checked, and select
# targets that an edit of one Value cannot change safely.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED FAULT_CLI OR NOT EXISTS "${FAULT_CLI}")
  message(FATAL_ERROR "the fault build of the command is missing: ${FAULT_CLI}")
endif()
set(base "${WORK}/roundtrip-integrity")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/upgrade" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/upgrade/bin/stub-upgrade" "upgrade\n")

function(cp_connectivity_project destination)
  file(REMOVE_RECURSE "${destination}")
  file(COPY "${FIXTURES}/connectivity-mini/" DESTINATION "${destination}")
endfunction()

# Replace text that occurs in the file exactly COUNT times.
function(cp_change_file path count old new out_path)
  file(READ "${path}" text)
  string(REPLACE "${old}" "" without "${text}")
  string(LENGTH "${text}" text_length)
  string(LENGTH "${without}" without_length)
  string(LENGTH "${old}" old_length)
  math(EXPR found "(${text_length}-${without_length})/${old_length}")
  if(NOT found EQUAL count)
    message(FATAL_ERROR "test setup: '${old}' occurs ${found} times in ${path}")
  endif()
  string(REPLACE "${old}" "${new}" text "${text}")
  file(WRITE "${out_path}" "${text}")
endfunction()

# Run the fault build. WHEN is COPY or CHECK. FILE is replaced with the bytes
# of REPLACEMENT immediately before that step.
function(cp_run_replaced stub when file replacement out_var res_var)
  cp_stub_cli(stub_cli "${base}/${stub}")
  cp_stub_share(stub_share "${base}/${stub}")
  cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_REPLACE_BEFORE_${when}=${file}|${replacement}"
    "${FAULT_CLI}" ${ARGN})
  cp_assert_empty_stderr("${err}" "replaced ${file}")
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${res_var} "${res}" PARENT_SCOPE)
endfunction()

# The uuid of a symbol is before its fields in the file.
function(cp_symbol_uuid text reference out_var)
  string(FIND "${text}" "\"Reference\" \"${reference}\"" at)
  string(SUBSTRING "${text}" 0 ${at} head)
  string(REGEX MATCHALL "\\(uuid \"[0-9a-f-]+\"\\)" uuids "${head}")
  list(GET uuids -1 last)
  string(REGEX REPLACE "^\\(uuid \"|\"\\)$" "" last "${last}")
  set(${out_var} "${last}" PARENT_SCOPE)
endfunction()

# Collect all failures, so that one run shows each case that is not protected.
set(failures "")
macro(cp_note_failure text)
  list(APPEND failures "${text}")
  message(STATUS "FAIL ${text}")
endmacro()

# A last argument is the complete message that the report must have.
function(cp_expect_refused label out res code reason copy)
  cp_json_get(found_reason ignored "${out}" "error" "reason")
  if(NOT res STREQUAL "${code}" OR NOT found_reason STREQUAL reason)
    cp_note_failure("${label}: exit ${res} reason ${found_reason}, expected ${code} ${reason}")
  endif()
  if(ARGC GREATER 6)
    cp_json_get(found_message ignored "${out}" "error" "message")
    if(NOT found_message STREQUAL "${ARGV6}")
      cp_note_failure("${label}: message '${found_message}', expected '${ARGV6}'")
    endif()
  endif()
  if(EXISTS "${copy}" OR EXISTS "${copy}.copperline-stage")
    cp_note_failure("${label}: output was left at the destination")
  endif()
  set(failures "${failures}" PARENT_SCOPE)
endfunction()

set(edit_child --edit-sheet channel.kicad_sch --edit-ref R102 --edit-value 3k3)
set(edit_root --edit-sheet connectivity-mini.kicad_sch --edit-ref TP3
  --edit-value "P3 longer")
set(edit_escape --edit-sheet channel.kicad_sch --edit-ref R102
  --edit-value "3k3\\x")

# --- The source changes between planning and copying -----------------------
cp_connectivity_project("${base}/plain")
set(plain "${base}/plain")
set(changed "${base}/changed")
file(MAKE_DIRECTORY "${changed}")
# KiCad saved the same sheet with more, fewer or the same number of bytes.
cp_change_file("${plain}/channel.kicad_sch" 1 "(paper \"A4\")"
  "(paper \"A4\")\n\t(title_block (title \"Saved\"))" "${changed}/longer")
cp_change_file("${plain}/channel.kicad_sch" 1 "(paper \"A4\")"
  "(paper \"A\")" "${changed}/shorter")
cp_change_file("${plain}/channel.kicad_sch" 1 "\"Value\" \"1k\""
  "\"Value\" \"9k\"" "${changed}/value")
cp_change_file("${plain}/channel.kicad_sch" 1 "(at 63.5 78.74)"
  "(at 63.5 78.75)" "${changed}/moved-dot")
file(READ "${plain}/channel.kicad_sch" whole)
string(LENGTH "${whole}" whole_length)
math(EXPR cut "${whole_length}-40")
string(SUBSTRING "${whole}" 0 ${cut} partial)
file(WRITE "${changed}/partial" "${partial}")
cp_change_file("${plain}/connectivity-mini.kicad_sch" 1 "(paper \"A4\")"
  "(paper \"A3\" )" "${changed}/root")
foreach(item "longer|child" "shorter|child" "value|child" "moved-dot|child"
    "partial|child" "longer|escape" "root|root")
  string(REPLACE "|" ";" fields "${item}")
  list(GET fields 0 name)
  list(GET fields 1 edit)
  set(sheet channel.kicad_sch)
  if(edit STREQUAL "root")
    set(sheet connectivity-mini.kicad_sch)
  endif()
  set(label "source ${name} ${edit}")
  set(copy "${base}/copy-source-${name}-${edit}")
  cp_connectivity_project("${base}/source")
  cp_run_replaced(stub COPY "${sheet}" "${changed}/${name}" out res
    roundtrip "${base}/source" --copy "${copy}" ${edit_${edit}})
  cp_expect_refused("${label}" "${out}" "${res}" 2 source_changed "${copy}")
  # The save of the other program stays.
  cp_assert_file_equal("${changed}/${name}" "${base}/source/${sheet}" "${label}")
endforeach()
# A changed sheet that is not edited no longer matches the planned inventory.
cp_change_file("${plain}/nested/tap.kicad_sch" 1 "\"Value\" \"2k2\""
  "\"Value\" \"3k9\"" "${changed}/tap")
foreach(name edit noop)
  set(copy "${base}/copy-source-tap-${name}")
  cp_connectivity_project("${base}/source")
  set(arguments "")
  if(name STREQUAL "edit")
    set(arguments ${edit_child})
  endif()
  cp_run_replaced(stub COPY nested/tap.kicad_sch "${changed}/tap" out res
    roundtrip "${base}/source" --copy "${copy}" ${arguments})
  cp_expect_refused("other sheet changed ${name}" "${out}" "${res}" 1
    copy_mismatch "${copy}")
endforeach()
# Control: a save with the same bytes does not stop the edit.
cp_connectivity_project("${base}/source")
cp_run_replaced(stub COPY channel.kicad_sch "${plain}/channel.kicad_sch" out res
  roundtrip "${base}/source" --copy "${base}/copy-source-same" ${edit_child})
cp_assert_eq("${res}" "0" "same bytes exit (${out})")
cp_json_assert_on("${out}" "same bytes identity"
  "conversion" "semantic_identity_preserved")
cp_json_assert_eq("${out}" "channel.kicad_sch" "same bytes changed file"
  "changed_files" 0)

# --- The staged copy is damaged before publication -------------------------
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${plain}" --copy "${base}/good" ${edit_child})
cp_assert_eq("${res}" "0" "good edit exit (${out})")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${plain}" --copy "${base}/good-escape" ${edit_escape})
cp_assert_eq("${res}" "0" "good escaped edit exit (${out})")
set(good "${base}/good/channel.kicad_sch")
cp_change_file("${good}" 1 "(paper \"A4\")" "(paper \"A3\")" "${changed}/prefix")
file(READ "${good}" text)
# The length stays the same, so only a comparison of the last part finds it.
string(REGEX REPLACE "\n\\)(\n?)$" " )\\1" text_suffix "${text}")
if(text_suffix STREQUAL text)
  message(FATAL_ERROR "test setup: the suffix did not change")
endif()
file(WRITE "${changed}/suffix" "${text_suffix}")
cp_change_file("${good}" 1 "\"Value\" \"3k3\"" "\"Value\" \"3k4\""
  "${changed}/wrong-value")
cp_change_file("${good}" 1 "\"Value\" \"3k3\"" "\"Value\" \"3k\""
  "${changed}/short-value")
cp_change_file("${good}" 1 "\"Value\" \"3k3\"" "\"Value\" \"1k\""
  "${changed}/not-edited")
cp_change_file("${good}" 1 "(xy 63.5 50.8) (xy 63.5 63.5)"
  "(xy 63.5 50.8) (xy 63.5 63.0)" "${changed}/wire")
# More text after the correct value, where the project reader ignores it.
cp_change_file("${good}" 1 "\"Value\" \"3k3\"" "\"Value\" \"3k3\" \"more\""
  "${changed}/more-text")
file(READ "${good}" text)
string(LENGTH "${text}" cut)
math(EXPR cut "${cut}-2")
string(SUBSTRING "${text}" 0 ${cut} text)
file(WRITE "${changed}/truncated" "${text}")
file(WRITE "${changed}/empty" "")
foreach(name prefix suffix wrong-value short-value not-edited more-text wire
    truncated empty)
  set(copy "${base}/copy-staged-${name}")
  cp_run_replaced(stub CHECK channel.kicad_sch "${changed}/${name}" out res
    roundtrip "${plain}" --copy "${copy}" ${edit_child})
  cp_expect_refused("staged ${name}" "${out}" "${res}" 1 copy_mismatch "${copy}")
endforeach()
cp_change_file("${base}/good-escape/channel.kicad_sch" 1
  "\"Value\" \"3k3\\\\x\"" "\"Value\" \"3k3\\x\"" "${changed}/not-escaped")
set(copy "${base}/copy-staged-not-escaped")
cp_run_replaced(stub CHECK channel.kicad_sch "${changed}/not-escaped" out res
  roundtrip "${plain}" --copy "${copy}" ${edit_escape})
cp_expect_refused("staged not escaped" "${out}" "${res}" 1 copy_mismatch
  "${copy}")
# Each file that is not edited is read back too, in every mode.
cp_change_file("${plain}/connectivity-mini.kicad_sch" 1 "(paper \"A4\")"
  "(paper \"A3\")" "${changed}/other-sheet")
file(WRITE "${changed}/project" "{}\n")
file(WRITE "${changed}/profile" "{}\n")
foreach(item "edit|connectivity-mini.kicad_sch|other-sheet"
    "noop|connectivity-mini.kicad_sch|other-sheet"
    "noop|connectivity-mini.kicad_pro|project"
    "toolchain|connectivity-mini.kicad_sch|other-sheet"
    "toolchain|copperline-toolchain.json|profile")
  string(REPLACE "|" ";" fields "${item}")
  list(GET fields 0 mode)
  list(GET fields 1 file)
  list(GET fields 2 name)
  set(arguments "")
  if(mode STREQUAL "edit")
    set(arguments ${edit_child})
  elseif(mode STREQUAL "toolchain")
    set(arguments --toolchain-only)
  endif()
  set(copy "${base}/copy-other-${mode}-${name}")
  cp_run_replaced(stub CHECK "${file}" "${changed}/${name}" out res
    roundtrip "${plain}" --copy "${copy}" ${arguments})
  cp_expect_refused("staged ${file} ${mode}" "${out}" "${res}" 1 copy_mismatch
    "${copy}")
endforeach()

# Control: the first recorded profile is a new file in the copy.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${plain}" --copy "${base}/good-toolchain" --toolchain-only)
cp_assert_eq("${res}" "0" "good toolchain-only copy (${out})")
cp_json_assert_on("${out}" "toolchain-only identity"
  "conversion" "semantic_identity_preserved")

# A conversion keeps each wire and dot. KiCad can write a number in another form.
cp_connectivity_project("${base}/old")
foreach(sheet connectivity-mini.kicad_sch channel.kicad_sch nested/tap.kicad_sch)
  cp_change_file("${base}/old/${sheet}" 1 "(version 20260306)"
    "(version 20231120)" "${base}/old/${sheet}")
endforeach()
set(channel "${plain}/channel.kicad_sch")
cp_change_file("${channel}" 1 "(xy 63.5 50.8) (xy 63.5 63.5)"
  "(xy 63.5 50.8) (xy 63.5 63.0)" "${changed}/conversion-wire")
cp_change_file("${channel}" 1 "(at 63.5 78.74)" "(at 63.5 78.75)"
  "${changed}/conversion-dot")
cp_change_file("${channel}" 1 "(junction\n\t\t(at 63.5 78.74)"
  "(unknown\n\t\t(at 63.5 78.74)" "${changed}/conversion-lost-dot")
foreach(name conversion-wire conversion-dot conversion-lost-dot)
  set(copy "${base}/copy-${name}")
  cp_run_replaced(upgrade CHECK channel.kicad_sch "${changed}/${name}" out res
    roundtrip "${base}/old" --copy "${copy}" --convert)
  cp_expect_refused("${name}" "${out}" "${res}" 5 conversion_mismatch "${copy}")
endforeach()
cp_change_file("${channel}" 1 "(xy 63.5 50.8) (xy 63.5 63.5)"
  "(xy 63.500 50.80) (xy 63.50 63.50000)" "${changed}/conversion-form")
cp_run_replaced(upgrade CHECK channel.kicad_sch "${changed}/conversion-form"
  out res roundtrip "${base}/old" --copy "${base}/copy-conversion-form" --convert)
cp_assert_eq("${res}" "0" "number form in a conversion (${out})")

# --- A reference that is also in another file -----------------------------
function(cp_refuse_edit label project reason sheet reference)
  cp_snapshot("${project}" before)
  set(copy "${project}-copy")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${project}" --copy "${copy}" --edit-sheet "${sheet}"
    --edit-ref "${reference}" --edit-value NEW)
  cp_expect_refused("${label}" "${out}" "${res}" 2 "${reason}" "${copy}")
  if(ARGC GREATER 5)
    cp_json_get(message ignored "${out}" "error" "message")
    if(NOT message MATCHES "${ARGV5}")
      cp_note_failure("${label}: message '${message}'")
    endif()
  endif()
  cp_snapshot("${project}" after)
  cp_assert_unchanged("${before}" "${after}" "${label} source")
  set(failures "${failures}" PARENT_SCOPE)
endfunction()

# R2 on power.kicad_sch becomes another symbol or another unit of R1, which is
# on the root sheet. The edit can start from each of the two files.
foreach(unit 1 2)
  set(project "${base}/two-files-unit-${unit}")
  cp_prepare_roundtrip_project("${project}")
  file(READ "${project}/power.kicad_sch" text)
  string(REPLACE "(reference \"R2\")\n\t\t\t\t\t(unit 1)"
    "(reference \"R1\")\n\t\t\t\t\t(unit ${unit})" text "${text}")
  string(REPLACE "\"Reference\" \"R2\"" "\"Reference\" \"R1\"" text "${text}")
  if(NOT text MATCHES "\\(reference \"R1\"\\)")
    message(FATAL_ERROR "test setup: the second R1 is missing")
  endif()
  file(WRITE "${project}/power.kicad_sch" "${text}")
  cp_refuse_edit("R1 in two files, unit ${unit}, root" "${project}"
    reference_not_unique roundtrip-mini.kicad_sch R1 "another sheet file")
  cp_refuse_edit("R1 in two files, unit ${unit}, child" "${project}"
    reference_not_unique power.kicad_sch R1 "another sheet file")
endforeach()
# Two units of one part in one file have two Value fields.
set(project "${base}/one-file-units")
cp_connectivity_project("${project}")
cp_change_file("${project}/connectivity-mini.kicad_sch" 1
  "(reference \"TP2\")\n\t\t\t\t\t(unit 1)"
  "(reference \"TP1\")\n\t\t\t\t\t(unit 2)"
  "${project}/connectivity-mini.kicad_sch")
cp_refuse_edit("units in one file" "${project}" invalid_target
  connectivity-mini.kicad_sch TP1 "unit")
# An edit through R102 also changes R202 and R302. A second R302 in the root
# file, or in another instance of the same file, stops it.
set(project "${base}/other-instance")
cp_connectivity_project("${project}")
cp_change_file("${project}/connectivity-mini.kicad_sch" 1 "(reference \"TP2\")"
  "(reference \"R302\")" "${project}/connectivity-mini.kicad_sch")
cp_refuse_edit("reference of another instance" "${project}"
  reference_not_unique channel.kicad_sch R102 "another sheet file")
set(project "${base}/same-file-instance")
cp_connectivity_project("${project}")
cp_change_file("${project}/channel.kicad_sch" 1 "(reference \"TP202\")"
  "(reference \"R302\")" "${project}/channel.kicad_sch")
cp_refuse_edit("reference in another instance of the file" "${project}"
  reference_not_unique channel.kicad_sch R102)
# The second R302 can be in the instance in which the edited symbol is R302.
# An edit through R302 finds the two symbols in one instance.
set(project "${base}/same-instance")
cp_connectivity_project("${project}")
cp_change_file("${project}/channel.kicad_sch" 1 "(reference \"TP302\")"
  "(reference \"R302\")" "${project}/channel.kicad_sch")
foreach(reference R102 R202)
  cp_refuse_edit("same instance, edit ${reference}" "${project}"
    reference_not_unique channel.kicad_sch ${reference}
    "another instance of the edit sheet")
endforeach()
cp_refuse_edit("same instance, edit R302" "${project}" invalid_target
  channel.kicad_sch R302 "more than one symbol")

# --- Symbols without annotation -------------------------------------------
# "R?" names no part. It does not stop an edit of a part with a reference.
# The other R? is in the same instance, another instance or another file.
function(cp_unannotated_project project)
  cp_connectivity_project("${project}")
  foreach(name ${ARGN})
    set(file channel.kicad_sch)
    if(name STREQUAL "TP2")
      set(file connectivity-mini.kicad_sch)
    endif()
    cp_change_file("${project}/${file}" 1 "(reference \"${name}\")"
      "(reference \"R?\")" "${project}/${file}")
  endforeach()
endfunction()
set(case 0)
foreach(names "R302,TP302" "R302,TP202" "R302,TP2" "TP302,TP301"
    "R202,R302,TP202,TP302")
  math(EXPR case "${case}+1")
  set(project "${base}/unannotated-${case}")
  string(REPLACE "," ";" names "${names}")
  cp_unannotated_project("${project}" ${names})
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${project}" --copy "${project}-copy" ${edit_child})
  if(NOT res STREQUAL "0")
    cp_note_failure("unannotated ${names}: exit ${res} ${out}")
    continue()
  endif()
  cp_json_assert_eq("${out}" "3" "unannotated ${names} instances"
    "edit" "instance_count")
  cp_change_file("${project}/channel.kicad_sch" 1 "\"Value\" \"1k\""
    "\"Value\" \"3k3\"" "${base}/wanted")
  cp_assert_file_equal("${base}/wanted" "${project}-copy/channel.kicad_sch"
    "unannotated ${names} bytes")
endforeach()
# "--edit-ref R?" selects a symbol only if no other symbol is R?.
set(project "${base}/unannotated-target")
cp_unannotated_project("${project}" R302)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${project}" --copy "${project}-copy" --edit-sheet channel.kicad_sch
  --edit-ref "R?" --edit-value 3k3)
cp_assert_eq("${res}" "0" "the only R? (${out})")
file(REMOVE_RECURSE "${project}-copy")
cp_unannotated_project("${project}" R302 TP302)
cp_refuse_edit("two R? in one instance" "${project}" invalid_target
  channel.kicad_sch "R?" "more than one symbol")
cp_unannotated_project("${project}" R302 TP2)
cp_refuse_edit("R? in two files" "${project}" reference_not_unique
  channel.kicad_sch "R?" "another sheet file")
# Two symbols with one reference and one identity cannot be told apart.
set(project "${base}/unannotated-same-identity")
cp_unannotated_project("${project}" R302 TP302)
file(READ "${project}/channel.kicad_sch" text)
cp_symbol_uuid("${text}" "R102" first)
cp_symbol_uuid("${text}" "TP102" second)
cp_change_file("${project}/channel.kicad_sch" 1 "(uuid \"${second}\")"
  "(uuid \"${first}\")" "${project}/channel.kicad_sch")
cp_refuse_edit("one identity for two symbols" "${project}" reference_not_unique
  channel.kicad_sch R102)

# --- Power symbols ---------------------------------------------------------
set(project "${base}/power")
cp_prepare_roundtrip_project("${project}")
set(definition "\t\t(symbol \"power:GND\"\n\t\t\t(power)\n\t\t\t(symbol \"GND_1_1\"\n\t\t\t\t(pin power_in line (at 0 0 270) (length 0)\n\t\t\t\t\t(name \"\" (effects (font (size 1.27 1.27))))\n\t\t\t\t\t(number \"1\" (effects (font (size 1.27 1.27))))\n\t\t\t\t)\n\t\t\t)\n\t\t)\n")
cp_change_file("${project}/power.kicad_sch" 1 "\t(lib_symbols\n"
  "\t(lib_symbols\n${definition}" "${project}/power.kicad_sch")
set(symbols "")
# The second symbol has a changed library definition under another name, so
# only its reference shows that it is a power symbol. The third has a normal
# reference, so only its definition shows it.
set(number 1)
foreach(item "#PWR01|power:GND" "#PWR02|power:Edited" "G1|power:GND"
    "#FLG01|power:PWR_FLAG")
  string(REPLACE "|" ";" fields "${item}")
  list(GET fields 0 reference)
  list(GET fields 1 library)
  string(APPEND symbols "\t(symbol\n\t\t(lib_id \"${library}\")\n\t\t(at 1${number} 10 0)\n\t\t(unit 1)\n\t\t(uuid \"aaaaaaaa-0000-4000-8000-00000000000${number}\")\n\t\t(property \"Reference\" \"${reference}\" (at 0 0 0))\n\t\t(property \"Value\" \"GND\" (at 0 0 0))\n\t\t(property \"Footprint\" \"\" (at 0 0 0))\n\t)\n")
  math(EXPR number "${number}+1")
endforeach()
cp_change_file("${project}/power.kicad_sch" 1 "\t(hierarchical_label"
  "${symbols}\t(hierarchical_label" "${project}/power.kicad_sch")
foreach(reference "#PWR01" "#PWR02" "G1" "#FLG01")
  cp_refuse_edit("power symbol ${reference}" "${project}" power_symbol
    power.kicad_sch "${reference}" "net")
endforeach()
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${project}" --copy "${base}/power-part-copy"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_assert_eq("${res}" "0" "part beside power symbols (${out})")

# --- Instance data of another project, and no instance data ----------------
set(other "\t\t\t(project \"other\"\n\t\t\t\t(path \"/99999999-0000-4000-8000-000000000001/99999999-0000-4000-8000-000000000002\"\n\t\t\t\t\t(reference \"R77\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n")
set(own_path "/11111111-1111-4111-8111-111111111111/22222222-2222-4222-8222-222222222222")
foreach(place before after)
  set(project "${base}/two-projects-${place}")
  cp_prepare_roundtrip_project("${project}")
  file(READ "${project}/power.kicad_sch" text)
  string(FIND "${text}" "\t\t(instances\n" at)
  string(LENGTH "\t\t(instances\n" skip)
  math(EXPR at "${at}+${skip}")
  if(place STREQUAL "after")
    string(FIND "${text}" "\t\t)\n\t)\n\t(hierarchical_label" at)
  endif()
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  file(WRITE "${project}/power.kicad_sch" "${head}${other}${tail}")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${project}" --copy "${project}-copy"
    --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
  cp_assert_eq("${res}" "0" "two projects ${place} (${out})")
  cp_json_assert_eq("${out}" "R2" "two projects ${place} reference"
    "edit" "instances" 0 "reference")
  cp_change_file("${project}/power.kicad_sch" 1 "\"4k7\"" "\"47k\""
    "${base}/wanted")
  cp_assert_file_equal("${base}/wanted" "${project}-copy/power.kicad_sch"
    "two projects ${place} bytes")
  # The reference that the symbol has in the other project selects nothing.
  file(REMOVE_RECURSE "${project}-copy")
  cp_refuse_edit("reference of another project ${place}" "${project}"
    invalid_target power.kicad_sch R77)
endforeach()
# Without an entry for the sheet path, the Reference field names the symbol.
set(project "${base}/no-entry")
cp_prepare_roundtrip_project("${project}")
cp_change_file("${project}/power.kicad_sch" 1
  "(path \"${own_path}\"\n\t\t\t\t\t(reference \"R2\")"
  "(path \"/99999999-0000-4000-8000-000000000003\"\n\t\t\t\t\t(reference \"R88\")"
  "${project}/power.kicad_sch")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${project}" --copy "${project}-copy"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_assert_eq("${res}" "0" "no instance entry (${out})")
cp_json_assert_eq("${out}" "R2" "no instance entry reference"
  "edit" "instances" 0 "reference")
file(REMOVE_RECURSE "${project}-copy")
cp_refuse_edit("reference of another path" "${project}" invalid_target
  power.kicad_sch R88)

# An empty reference in the entry of the path has the same effect.
set(project "${base}/empty-entry")
cp_prepare_roundtrip_project("${project}")
cp_change_file("${project}/power.kicad_sch" 1 "(reference \"R2\")"
  "(reference \"\")" "${project}/power.kicad_sch")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${project}" --copy "${project}-copy"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_assert_eq("${res}" "0" "empty instance reference (${out})")

# --- The length of the staging path ----------------------------------------
# The longest file that the command reads again from the staged copy is
# connectivity-mini.kicad_sch. Its path has 1023 bytes for a destination of 978
# bytes, because the staging directory has the suffix .copperline-stage.
#
# The name of the destination has its own limit of 110 bytes, with the same
# reason. In these cases the parent always has PARENT_BYTES bytes, so that the
# name has at most 64 bytes and only the path can stop the command. The message
# shows which limit stopped it.
set(parent_bytes 930)
set(path_message "The path of a file in the copy, with the staging suffix, exceeds the documented budget.")
set(name_message "The copy staging path exceeds the documented budget.")

# Add directories to START until the path has BYTES bytes. No name has more than
# 40 bytes.
function(cp_pad_path start bytes out_var)
  set(path "${start}")
  string(LENGTH "${path}" length)
  math(EXPR rest "${bytes}-${length}")
  if(rest LESS 2)
    message(FATAL_ERROR "test setup: the test directory has ${length} bytes and must have at most ${bytes}-2. Use a shorter TMPDIR: ${start}")
  endif()
  while(rest GREATER 0)
    set(part 41)
    if(rest LESS part)
      set(part ${rest})
    elseif(rest EQUAL 42)
      # One byte cannot be a directory.
      set(part 40)
    endif()
    math(EXPR name_length "${part}-1")
    string(REPEAT "d" ${name_length} name)
    string(APPEND path "/${name}")
    math(EXPR rest "${rest}-${part}")
  endwhile()
  set(${out_var} "${path}" PARENT_SCOPE)
endfunction()

# Each length of the temporary directory gives the same parent length. The
# longest TMPDIR that macOS makes has less than 100 bytes.
string(REPEAT "d" 41 too_long)
foreach(start_bytes RANGE 2 928)
  string(REPEAT "t" ${start_bytes} start)
  cp_pad_path("${start}" ${parent_bytes} padded)
  string(LENGTH "${padded}" padded_bytes)
  if(NOT padded_bytes EQUAL parent_bytes OR padded MATCHES "//|/$"
     OR padded MATCHES "/${too_long}")
    message(FATAL_ERROR "test setup: ${start_bytes} bytes give ${padded_bytes}: ${padded}")
  endif()
endforeach()

if(UNIX)
  file(REAL_PATH "${base}" short_parent)
  # Start from two lengths. Before the correction, the case added 41 bytes until
  # the parent had at least 860 bytes. A parent of 860 to 866 bytes then needed
  # a name of more than 110 bytes. The second start gives such a parent (864).
  set(first_start "${short_parent}/P")
  string(LENGTH "${short_parent}/Q" length)
  math(EXPR more "(864-${length}%41)%41")
  string(REPEAT "q" ${more} more_text)
  set(second_start "${short_parent}/Q${more_text}")
  if(more EQUAL 0)
    string(APPEND first_start "pppppppppppppppppppp")
  endif()
  foreach(start "${first_start}" "${second_start}")
    string(LENGTH "${start}" start_bytes)
    set(old_bytes ${start_bytes})
    while(old_bytes LESS 860)
      math(EXPR old_bytes "${old_bytes}+41")
    endwhile()
    message(STATUS "staging path: start ${start_bytes} bytes, old parent ${old_bytes} bytes")
    cp_pad_path("${start}" ${parent_bytes} parent)
    file(MAKE_DIRECTORY "${parent}")
    foreach(item "978|0" "979|2" "995|2")
      string(REPLACE "|" ";" fields "${item}")
      list(GET fields 0 total)
      list(GET fields 1 code)
      math(EXPR rest "${total}-${parent_bytes}-1")
      string(REPEAT "e" ${rest} name)
      set(copy "${parent}/${name}")
      foreach(mode noop edit toolchain)
        set(arguments "")
        if(mode STREQUAL "edit")
          set(arguments ${edit_child})
        elseif(mode STREQUAL "toolchain")
          set(arguments --toolchain-only)
        endif()
        set(label "destination ${total} ${mode} start ${start_bytes}")
        cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
          roundtrip "${plain}" --copy "${copy}" ${arguments})
        if(code EQUAL 0)
          cp_assert_eq("${res}" "0" "${label} (${out})")
          file(REMOVE_RECURSE "${copy}")
        else()
          cp_expect_refused("${label}" "${out}" "${res}" 2 limit_exceeded
            "${copy}" "${path_message}")
        endif()
      endforeach()
      # A conversion also stops before it starts the tool.
      if(NOT code EQUAL 0)
        cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out err res
          roundtrip "${base}/old" --copy "${copy}" --convert)
        cp_expect_refused("destination ${total} convert start ${start_bytes}"
          "${out}" "${res}" 2 limit_exceeded "${copy}" "${path_message}")
      endif()
    endforeach()
    # In a project with shorter sheet names the limit is 988 bytes, because its
    # longest name is endings.kicad_sch.
    foreach(item "988|0" "989|2")
      string(REPLACE "|" ";" fields "${item}")
      list(GET fields 0 total)
      list(GET fields 1 code)
      math(EXPR rest "${total}-${parent_bytes}-1")
      string(REPEAT "e" ${rest} name)
      set(copy "${parent}/${name}")
      set(label "short names ${total} start ${start_bytes}")
      cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
        roundtrip "${FIXTURES}/line-endings/lf" --copy "${copy}")
      if(code EQUAL 0)
        cp_assert_eq("${res}" "0" "${label} (${out})")
        file(REMOVE_RECURSE "${copy}")
      else()
        cp_expect_refused("${label}" "${out}" "${res}" 2 limit_exceeded
          "${copy}" "${path_message}")
      endif()
    endforeach()
  endforeach()

  # --- The length of the destination name ----------------------------------
  # A name has at most 127 bytes, and the suffix .copperline-stage has 17. With
  # a short parent only the name can stop the command.
  string(LENGTH "${short_parent}" length)
  if(length GREATER 800)
    message(FATAL_ERROR "test setup: use a shorter TMPDIR: ${short_parent}")
  endif()
  foreach(item "110|0" "111|2" "127|2")
    string(REPLACE "|" ";" fields "${item}")
    list(GET fields 0 total)
    list(GET fields 1 code)
    string(REPEAT "n" ${total} name)
    set(copy "${short_parent}/${name}")
    foreach(mode noop edit toolchain convert)
      set(source "${plain}")
      set(stub stub)
      set(arguments "")
      if(mode STREQUAL "edit")
        set(arguments ${edit_child})
      elseif(mode STREQUAL "toolchain")
        set(arguments --toolchain-only)
      elseif(mode STREQUAL "convert")
        set(source "${base}/old")
        set(stub upgrade)
        set(arguments --convert)
      endif()
      set(label "name of ${total} bytes ${mode}")
      cp_run_stub("${base}/${stub}" "${base}/empty" "${base}/cwd" out err res
        roundtrip "${source}" --copy "${copy}" ${arguments})
      if(code EQUAL 0)
        cp_assert_eq("${res}" "0" "${label} (${out})")
        cp_assert_published("${copy}" "${label}")
        file(REMOVE_RECURSE "${copy}")
      else()
        cp_expect_refused("${label}" "${out}" "${res}" 2 limit_exceeded
          "${copy}" "${name_message}")
      endif()
    endforeach()
  endforeach()
endif()

# --- Edits in direct succession --------------------------------------------
# Each edit starts from the copy of the edit before it. The last one restores
# the first value, so all bytes must be equal to the original again.
set(from "${plain}")
set(step 0)
foreach(value 9 "a much longer value than before" "\\" "\\\\" 22k 1k)
  math(EXPR step "${step}+1")
  set(to "${base}/chain-${step}")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${from}" --copy "${to}" --edit-sheet channel.kicad_sch
    --edit-ref R202 --edit-value "${value}")
  cp_assert_eq("${res}" "0" "chain ${step} exit (${out})")
  cp_json_assert_eq("${out}" "${value}" "chain ${step} new value"
    "edit" "new_value")
  if(step GREATER 1)
    cp_json_assert_eq("${out}" "${last_value}" "chain ${step} old value"
      "edit" "old_value")
  endif()
  set(last_value "${value}")
  set(from "${to}")
endforeach()
cp_snapshot("${plain}" chain_first)
cp_snapshot("${from}" chain_last)
cp_assert_unchanged("${chain_first}" "${chain_last}" "chain back to the start")
# The same edit twice from one source gives the same bytes and refuses to
# replace the first result.
foreach(number 1 2)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${plain}" --copy "${base}/again-${number}" ${edit_child})
  cp_assert_eq("${res}" "0" "again ${number} exit (${out})")
endforeach()
cp_snapshot("${base}/again-1" again_first)
cp_snapshot("${base}/again-2" again_second)
cp_assert_unchanged("${again_first}" "${again_second}" "same edit twice")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${plain}" --copy "${base}/again-1" ${edit_child})
cp_expect_error("${res}" "${out}" "2" "invalid_input" "destination_exists"
  "third edit")
cp_snapshot("${base}/again-1" again_third)
cp_assert_unchanged("${again_first}" "${again_third}" "first result stays")

if(failures)
  list(LENGTH failures count)
  message(FATAL_ERROR "${count} unprotected cases")
endif()
message(STATUS "PASS installed_roundtrip_integrity")
