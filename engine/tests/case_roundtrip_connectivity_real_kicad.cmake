# Connection dots, nets, pins and values survive a Copperline copy, a Value
# edit, a KiCad re-save, and an edit followed by a re-save. KiCad exports the
# netlist. A hand-written list is the reference for every step.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
include("${SCRIPTS}/connectivity_helpers.cmake")

foreach(name REAL_KICAD_CLI REAL_KICAD_SHARE REAL_KICAD_COMMIT)
  if(NOT DEFINED ${name} OR "${${name}}" STREQUAL "")
    message(FATAL_ERROR "${name} is required")
  endif()
endforeach()
set(base "${WORK}/roundtrip-connectivity")
cp_make_empty("${base}")
cp_private_temp("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
set(expected_file "${FIXTURES}/expected/connectivity-mini.txt")
set(sheets connectivity-mini.kicad_sch channel.kicad_sch nested/tap.kicad_sch)

function(cp_real_copperline label out_var)
  cp_run("${base}/cwd" out err res
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" ${ARGN})
  cp_assert_eq("${res}" "0" "${label} exit (${out}${err})")
  cp_json_assert_on("${out}" "${label} ok" "ok")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(cp_check_project project changes out_res out_err)
  cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}"
    "-DPROJECT=${project}/connectivity-mini.kicad_sch"
    "-DEXPECTED=${expected_file}" "-DKICAD_CLI=${REAL_KICAD_CLI}"
    "-DNETLIST=${base}/current.net" "-DCHANGES=${changes}"
    -P "${SCRIPTS}/check_connectivity.cmake")
  set(${out_res} "${res}" PARENT_SCOPE)
  set(${out_err} "${err}" PARENT_SCOPE)
endfunction()

function(cp_expect_connected project changes label)
  cp_check_project("${project}" "${changes}" res err)
  cp_assert_eq("${res}" "0" "${label} (${err})")
endfunction()

# Save every sheet file with KiCad. The extra blanks added first are not KiCad
# output, so unchanged file bytes would show that KiCad did not write the file.
function(cp_resave project label)
  foreach(sheet IN LISTS sheets)
    file(READ "${project}/${sheet}" text)
    string(REPLACE "(paper " "(paper    " padded "${text}")
    if(padded STREQUAL text)
      message(FATAL_ERROR "${label}: no text to pad in ${sheet}")
    endif()
    file(WRITE "${project}/${sheet}" "${padded}")
    cp_run("${base}/cwd" out err res "${REAL_KICAD_CLI}" sch upgrade --force
      "${project}/${sheet}")
    cp_assert_eq("${res}" "0" "${label} re-save ${sheet} (${out}${err})")
    file(READ "${project}/${sheet}" saved)
    if(saved MATCHES "[(]paper    ")
      message(FATAL_ERROR "${label}: KiCad did not write ${sheet}")
    endif()
  endforeach()
endfunction()

file(COPY "${FIXTURES}/connectivity-mini/" DESTINATION "${base}/source")
cp_snapshot("${base}/source" source_before)
file(COPY "${base}/source/" DESTINATION "${base}/reference")
cp_expect_connected("${base}/reference" "" "source")

# 1. Re-save without Copperline.
cp_resave("${base}/reference" "source")
cp_expect_connected("${base}/reference" "" "re-saved source")

# 2. No-op copy, then re-save.
cp_real_copperline("no-op" out roundtrip "${base}/source" --copy "${base}/noop")
cp_snapshot("${base}/noop" noop_copy)
cp_assert_unchanged("${source_before}" "${noop_copy}" "no-op bytes")
cp_expect_connected("${base}/noop" "" "no-op copy")
cp_resave("${base}/noop" "no-op")
cp_expect_connected("${base}/noop" "" "re-saved no-op copy")

# 3. Edits, each followed by a check, a re-save and a check. Each edit starts
# from the re-saved result of the edit before it. A shared file changes the
# value of every instance, so the reported references are the changed values.
set(current "${base}/source")
set(changes "")
set(step 0)
foreach(edit
    "connectivity-mini.kicad_sch|TP3|P3-longer-value"
    "channel.kicad_sch|R202|3k3"
    "channel.kicad_sch|R301|9k1"
    "nested/tap.kicad_sch|R221|1k")
  math(EXPR step "${step}+1")
  string(REPLACE "|" ";" fields "${edit}")
  list(GET fields 0 sheet)
  list(GET fields 1 reference)
  list(GET fields 2 value)
  set(copy "${base}/edit-${step}")
  cp_real_copperline("edit ${reference}" out roundtrip "${current}"
    --copy "${copy}" --edit-sheet "${sheet}" --edit-ref "${reference}"
    --edit-value "${value}")
  cp_json_assert_eq("${out}" "10.0.8+${REAL_KICAD_COMMIT}"
    "edit ${reference} build" "toolchain" "selected" "exact_build")
  cp_json_length("${out}" count "edit" "instances")
  math(EXPR last "${count}-1")
  foreach(i RANGE 0 ${last})
    cp_json_get(changed error "${out}" "edit" "instances" ${i} "reference")
    if(changes)
      string(APPEND changes ",")
    endif()
    string(APPEND changes "${changed}=${value}")
  endforeach()
  cp_expect_connected("${copy}" "${changes}" "edit ${reference}")
  file(READ "${base}/current.net" before_text)
  cp_resave("${copy}" "edit ${reference}")
  cp_expect_connected("${copy}" "${changes}" "re-saved edit ${reference}")
  # The complete net section, with pin names and types, stays the same.
  file(READ "${base}/current.net" after_text)
  foreach(part before after)
    string(FIND "${${part}_text}" "(nets" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "netlist has no nets")
    endif()
    string(SUBSTRING "${${part}_text}" ${at} -1 ${part}_nets)
  endforeach()
  cp_assert_eq("${after_nets}" "${before_nets}" "edit ${reference} netlist")
  set(current "${copy}")
endforeach()
cp_assert_eq("${changes}"
  "TP3=P3-longer-value,R102=3k3,R202=3k3,R302=3k3,R101=9k1,R201=9k1,R301=9k1,R111=1k,R121=1k,R211=1k,R221=1k,R311=1k,R321=1k"
  "reported instances")
cp_real_copperline("inspect result" out inspect "${current}")
cp_json_assert_eq("${out}" "10" "final sheet instances" "project" "sheet_count")
cp_json_assert_eq("${out}" "62" "final part instances" "project" "parts_count")

# 4. KiCad converts an older format on the copy. Numbers with more zeros have
# the same position. The wires and dots are compared by the command, and the
# complete connections by the independent check.
file(COPY "${base}/source/" DESTINATION "${base}/old")
foreach(sheet IN LISTS sheets)
  file(READ "${base}/old/${sheet}" text)
  string(REPLACE "(version 20260306)" "(version 20250114)" text "${text}")
  string(REGEX REPLACE "[(]xy ([-0-9]+) " "(xy \\1.000 " text "${text}")
  string(REPLACE "(at 63.5 " "(at 63.500 " text "${text}")
  file(WRITE "${base}/old/${sheet}" "${text}")
endforeach()
cp_real_copperline("conversion" out roundtrip "${base}/old"
  --copy "${base}/converted" --convert)
cp_json_assert_on("${out}" "conversion performed" "conversion" "performed")
cp_json_assert_on("${out}" "conversion identity"
  "conversion" "semantic_identity_preserved")
cp_expect_connected("${base}/converted" "" "converted copy")

# 5. Controls: the same check must fail when one connection dot is lost or
# added. The dot of the split wires has no electrical effect, so only its own
# record can show the loss.
function(cp_control name sheet position expect)
  set(project "${base}/control-${name}")
  file(COPY "${base}/source/" DESTINATION "${project}")
  file(READ "${project}/${sheet}" text)
  string(REPLACE "." "[.]" pattern "${position}")
  string(REGEX REPLACE
    "\t[(]junction\r?\n\t\t[(]at ${pattern}[)]\r?\n[^\n]*\n[^\n]*\n[^\n]*\n\t[)]\r?\n"
    "" changed "${text}")
  if(changed STREQUAL text)
    message(FATAL_ERROR "control ${name} did not remove a connection dot")
  endif()
  file(WRITE "${project}/${sheet}" "${changed}")
  cp_check_project("${project}" "" res err)
  string(FIND "${err}" "connectivity_changed" at)
  string(FIND "${err}" "${expect}" lost_at)
  if(res EQUAL 0 OR at EQUAL -1 OR lost_at EQUAL -1)
    message(FATAL_ERROR "control ${name} was not detected: ${res} ${err}")
  endif()
  cp_resave("${project}" "control ${name}")
  cp_check_project("${project}" "" res err)
  string(FIND "${err}" "${expect}" lost_at)
  if(res EQUAL 0 OR lost_at EQUAL -1)
    message(FATAL_ERROR
      "control ${name} was not detected after a re-save: ${res} ${err}")
  endif()
endfunction()
cp_control(tee connectivity-mini.kicad_sch "38.1 25.4"
  "net|/TEE|TP1.1 TP2.1 TP3.1")
cp_control(cross connectivity-mini.kicad_sch "76.2 25.4"
  "net|/CROSS|TP4.1 TP5.1 TP6.1 TP7.1")
cp_control(split connectivity-mini.kicad_sch "190.5 25.4"
  "junction|connectivity-mini.kicad_sch|190.5 25.4|")
cp_control(shared channel.kicad_sch "63.5 78.74"
  "net|/Channel C/MID|R301.2 R302.1 R321.1 TP321.1")
cp_control(nested nested/tap.kicad_sch "63.5 76.2"
  "net|/Channel B/Tap 2/NODE|R221.2 TP222.1 TP223.1 TP224.1")

file(COPY "${base}/source/" DESTINATION "${base}/control-added")
file(READ "${base}/control-added/connectivity-mini.kicad_sch" text)
string(REPLACE "(at 190.5 25.4)" "(at 114.3 25.4)" changed "${text}")
if(changed STREQUAL text)
  message(FATAL_ERROR "control did not move a connection dot")
endif()
file(WRITE "${base}/control-added/connectivity-mini.kicad_sch" "${changed}")
cp_check_project("${base}/control-added" "" res err)
if(res EQUAL 0 OR NOT err MATCHES "net./BAR.TP10.1 TP8.1 TP9.1")
  message(FATAL_ERROR "added connection was not detected: ${res} ${err}")
endif()

# 5. KiCad reads an edited file with each line-ending style.
foreach(style lf lf-no-final crlf crlf-no-final mixed mixed-no-final)
  cp_real_copperline("${style} edit" out roundtrip
    "${FIXTURES}/line-endings/${style}" --copy "${base}/endings-${style}"
    --edit-sheet child.kicad_sch --edit-ref R2 --edit-value 1)
  cp_run("${base}/cwd" out err res "${REAL_KICAD_CLI}" sch export netlist
    --format kicadsexpr -o "${base}/endings.net"
    "${base}/endings-${style}/endings.kicad_sch")
  cp_assert_eq("${res}" "0" "${style} netlist (${out}${err})")
  cp_read_netlist("${base}/endings.net" lines)
  list(FILTER lines INCLUDE REGEX "^value")
  list(SORT lines)
  cp_assert_eq("${lines}" "value|R1|10k;value|R2|1" "${style} values")
endforeach()

cp_snapshot("${base}/source" source_after)
cp_assert_unchanged("${source_before}" "${source_after}" "connectivity source")
message(STATUS "PASS installed_roundtrip_connectivity_real_kicad")
