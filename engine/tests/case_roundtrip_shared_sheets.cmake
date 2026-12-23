# One sheet file used several times: inspect every instance, copy without
# change, and edit a Value that belongs to every instance of the file.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/test_helpers.cmake")
include("${SCRIPTS}/connectivity_helpers.cmake")

set(base "${WORK}/roundtrip-shared-sheets")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
set(expected_file "${FIXTURES}/expected/connectivity-mini.txt")
cp_read_expected("${expected_file}" "" expected_lines)

function(cp_shared_project destination)
  file(REMOVE_RECURSE "${destination}")
  file(COPY "${FIXTURES}/connectivity-mini/" DESTINATION "${destination}")
endfunction()

function(cp_shared_run out_var)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res ${ARGN})
  cp_assert_eq("${res}" "0" "${ARGN} exit (${out}${err})")
  cp_assert_empty_stderr("${err}" "${ARGN}")
  cp_json_assert_on("${out}" "${ARGN} ok" "ok")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# Name a sheet instance as KiCad does: /Channel A/Tap 1/
function(cp_sheet_human_path json index out_var)
  set(path "/")
  foreach(level RANGE 1 32)
    cp_json_get(parent error "${json}" "sheets" ${index} "parent_index")
    if(parent LESS 0 OR parent STREQUAL "null" OR parent STREQUAL "")
      break()
    endif()
    cp_json_get(name error "${json}" "sheets" ${index} "name")
    set(path "/${name}${path}")
    set(index "${parent}")
  endforeach()
  set(${out_var} "${path}" PARENT_SCOPE)
endfunction()

cp_shared_project("${base}/project")
cp_snapshot("${base}/project" source_before)

# Counts are per instance: one root, three channels and six taps.
cp_shared_run(inventory inspect "${base}/project")
cp_json_assert_eq("${inventory}" "10" "sheet instances" "project" "sheet_count")
set(expected_parts "${expected_lines}")
list(FILTER expected_parts INCLUDE REGEX "^value[|]")
list(LENGTH expected_parts expected_part_count)
cp_assert_eq("${expected_part_count}" "62" "hand-written part count")
cp_json_assert_eq("${inventory}" "62" "part instances" "project" "parts_count")
# This number counts different label names, not electrical nets.
cp_json_assert_eq("${inventory}" "14" "label names" "project" "nets_count")

set(human_paths "")
foreach(index RANGE 0 9)
  cp_sheet_human_path("${inventory}" ${index} human)
  list(APPEND human_paths "${human}")
endforeach()
list(SORT human_paths)
set(expected_paths "/" "/Channel A/" "/Channel A/Tap 1/" "/Channel A/Tap 2/"
  "/Channel B/" "/Channel B/Tap 1/" "/Channel B/Tap 2/"
  "/Channel C/" "/Channel C/Tap 1/" "/Channel C/Tap 2/")
cp_assert_eq("${human_paths}" "${expected_paths}" "sheet instance paths")

# Every instance part has its own reference on its own sheet instance. The
# reported value is the stored text. KiCad resolves the variable per instance.
foreach(item
    "R101|/Channel A/|channel.kicad_sch|\${RVAL}"
    "R201|/Channel B/|channel.kicad_sch|\${RVAL}"
    "R301|/Channel C/|channel.kicad_sch|\${RVAL}"
    "R102|/Channel A/|channel.kicad_sch|1k"
    "R202|/Channel B/|channel.kicad_sch|1k"
    "R302|/Channel C/|channel.kicad_sch|1k"
    "R111|/Channel A/Tap 1/|nested/tap.kicad_sch|2k2"
    "R121|/Channel A/Tap 2/|nested/tap.kicad_sch|2k2"
    "R211|/Channel B/Tap 1/|nested/tap.kicad_sch|2k2"
    "R221|/Channel B/Tap 2/|nested/tap.kicad_sch|2k2"
    "R311|/Channel C/Tap 1/|nested/tap.kicad_sch|2k2"
    "R321|/Channel C/Tap 2/|nested/tap.kicad_sch|2k2")
  string(REPLACE "|" ";" fields "${item}")
  list(GET fields 0 reference)
  list(GET fields 1 sheet_path)
  list(GET fields 2 sheet_file)
  list(GET fields 3 value)
  cp_shared_run(part inspect "${base}/project" --part ${reference})
  cp_json_assert_on("${part}" "${reference} found" "selection" "found")
  cp_json_assert_eq("${part}" "${reference}" "${reference} name"
    "selection" "reference")
  cp_json_assert_eq("${part}" "${value}" "${reference} value"
    "selection" "value")
  cp_json_assert_eq("${part}" "${sheet_file}" "${reference} file"
    "selection" "sheet_file")
  cp_json_get(index error "${part}" "selection" "sheet_index")
  cp_sheet_human_path("${part}" ${index} human)
  cp_assert_eq("${human}" "${sheet_path}" "${reference} sheet instance")
endforeach()

# A local label is reported once for each sheet instance. The instance names
# match every net with that label in the hand-written list.
foreach(label MID RETURN NODE)
  cp_shared_run(net inspect "${base}/project" --net ${label})
  cp_json_length("${net}" occurrence_count "selection" "occurrences")
  cp_json_assert_eq("${net}" "${occurrence_count}" "${label} count"
    "selection" "occurrence_count")
  math(EXPR last "${occurrence_count}-1")
  set(found_nets "")
  foreach(i RANGE 0 ${last})
    cp_json_get(index error "${net}" "selection" "occurrences" ${i} "sheet_index")
    cp_sheet_human_path("${net}" ${index} human)
    list(APPEND found_nets "${human}${label}")
  endforeach()
  set(expected_nets "")
  foreach(line IN LISTS expected_lines)
    if(line MATCHES "^net[|](/.*/${label})[|]")
      list(APPEND expected_nets "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  list(SORT found_nets)
  list(SORT expected_nets)
  cp_assert_eq("${found_nets}" "${expected_nets}" "${label} instances")
endforeach()

function(cp_check_junctions project_dir label)
  cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}"
    "-DPROJECT=${project_dir}/connectivity-mini.kicad_sch"
    "-DEXPECTED=${expected_file}" -DJUNCTIONS_ONLY=ON
    -P "${SCRIPTS}/check_connectivity.cmake")
  cp_assert_eq("${res}" "0" "${label} connection dots (${err})")
endfunction()

# No-op: every byte of every shared file stays.
cp_shared_run(noop roundtrip "${base}/project" --copy "${base}/noop")
cp_json_length("${noop}" changed "changed_files")
cp_assert_eq("${changed}" "0" "no-op changed files")
cp_snapshot("${base}/noop" noop_copy)
cp_assert_unchanged("${source_before}" "${noop_copy}" "no-op bytes")
cp_check_junctions("${base}/noop" "no-op")

# Control: the check finds one lost dot in a file with no other change.
file(READ "${base}/noop/channel.kicad_sch" damaged)
string(REGEX REPLACE
  "\t\\(junction\r?\n\t\t\\(at 63.5 78.74\\)\r?\n[^\n]*\n[^\n]*\n[^\n]*\n\t\\)\r?\n"
  "" removed "${damaged}")
if(removed STREQUAL damaged)
  message(FATAL_ERROR "control did not remove a connection dot")
endif()
file(WRITE "${base}/noop/channel.kicad_sch" "${removed}")
cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}"
  "-DPROJECT=${base}/noop/connectivity-mini.kicad_sch"
  "-DEXPECTED=${expected_file}" -DJUNCTIONS_ONLY=ON
  -P "${SCRIPTS}/check_connectivity.cmake")
if(res EQUAL 0 OR NOT err MATCHES "connectivity_changed"
   OR NOT err MATCHES "channel.kicad_sch.63.5 78.74")
  message(FATAL_ERROR "lost connection dot was not detected: ${res} ${err}")
endif()

# Check one shared edit: all instances are reported, one file changes, and
# only the bytes of the value change. EXPECTED_INSTANCES has items REF@PATH.
function(cp_check_shared_edit name sheet_arg sheet reference old new)
  set(copy "${base}/edit-${name}")
  cp_shared_run(out roundtrip "${base}/project" --copy "${copy}"
    --edit-sheet "${sheet_arg}" --edit-ref "${reference}" --edit-value "${new}")
  cp_json_assert_eq("${out}" "${sheet}" "${name} sheet" "edit" "sheet")
  cp_json_assert_eq("${out}" "${reference}" "${name} reference"
    "edit" "reference")
  cp_json_assert_eq("${out}" "${old}" "${name} old value" "edit" "old_value")
  cp_json_assert_eq("${out}" "${new}" "${name} new value" "edit" "new_value")
  cp_json_length("${out}" changed "changed_files")
  cp_assert_eq("${changed}" "1" "${name} changed files")
  cp_json_assert_eq("${out}" "${sheet}" "${name} changed file"
    "changed_files" 0)

  list(LENGTH ARGN count)
  cp_json_assert_eq("${out}" "${count}" "${name} instance count"
    "edit" "instance_count")
  cp_json_length("${out}" listed "edit" "instances")
  cp_assert_eq("${listed}" "${count}" "${name} instance list length")
  cp_shared_run(sheets inspect "${base}/project")
  math(EXPR last "${count}-1")
  set(found "")
  foreach(i RANGE 0 ${last})
    cp_json_get(ref error "${out}" "edit" "instances" ${i} "reference")
    cp_json_get(path error "${out}" "edit" "instances" ${i} "path")
    # The instance path must be one from the inventory, in KiCad names.
    foreach(index RANGE 0 9)
      cp_json_get(candidate error "${sheets}" "sheets" ${index} "path")
      if(candidate STREQUAL path)
        cp_sheet_human_path("${sheets}" ${index} human)
        list(APPEND found "${ref}@${human}")
      endif()
    endforeach()
  endforeach()
  set(wanted ${ARGN})
  list(SORT found)
  list(SORT wanted)
  cp_assert_eq("${found}" "${wanted}" "${name} affected instances")
  if(count GREATER 1)
    cp_json_assert_match("${out}" "${count} instances" "${name} summary" "summary")
  endif()

  foreach(file connectivity-mini.kicad_pro connectivity-mini.kicad_sch
      channel.kicad_sch nested/tap.kicad_sch connectivity-local.kicad_sym
      sym-lib-table)
    if(NOT file STREQUAL sheet)
      cp_assert_file_equal("${base}/project/${file}" "${copy}/${file}"
        "${name} unrelated ${file}")
    endif()
  endforeach()
  # Independent byte check on hexadecimal text: replace the one stored value.
  file(READ "${base}/project/${sheet}" before HEX)
  file(READ "${copy}/${sheet}" after HEX)
  string(HEX "\"Value\" \"${old}\"" old_hex)
  string(HEX "\"Value\" \"${new}\"" new_hex)
  string(FIND "${before}" "${old_hex}" first)
  string(FIND "${before}" "${old_hex}" final REVERSE)
  if(first EQUAL -1 OR NOT first EQUAL final)
    message(FATAL_ERROR "${name}: the old value is not unique in ${sheet}")
  endif()
  string(REPLACE "${old_hex}" "${new_hex}" wanted_bytes "${before}")
  if(NOT after STREQUAL wanted_bytes)
    message(FATAL_ERROR "${name}: bytes other than the value changed")
  endif()
  cp_check_junctions("${copy}" "${name}")
endfunction()

set(channel_r2 "R102@/Channel A/" "R202@/Channel B/" "R302@/Channel C/")
cp_check_shared_edit(first channel.kicad_sch channel.kicad_sch R102 1k 3k3
  ${channel_r2})
# The reference of any instance selects the same symbol.
cp_check_shared_edit(second channel.kicad_sch channel.kicad_sch R202 1k 3k3
  ${channel_r2})
cp_check_shared_edit(last channel.kicad_sch channel.kicad_sch R302 1k 3k3
  ${channel_r2})
cp_check_shared_edit(case CHANNEL.kicad_sch channel.kicad_sch R102 1k 3k3
  ${channel_r2})
cp_check_shared_edit(nested nested/tap.kicad_sch nested/tap.kicad_sch R221
  2k2 5k6 "R111@/Channel A/Tap 1/" "R121@/Channel A/Tap 2/"
  "R211@/Channel B/Tap 1/" "R221@/Channel B/Tap 2/"
  "R311@/Channel C/Tap 1/" "R321@/Channel C/Tap 2/")
# A stored variable is one text for all instances too.
cp_check_shared_edit(variable channel.kicad_sch channel.kicad_sch R201
  "\${RVAL}" 9k1 "R101@/Channel A/" "R201@/Channel B/" "R301@/Channel C/")
# Control: a part on a sheet that is used once has one instance.
cp_check_shared_edit(single connectivity-mini.kicad_sch
  connectivity-mini.kicad_sch TP3 P3 P3-new "TP3@/")

# A reference on another sheet is not found on this one.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${base}/project" --copy "${base}/wrong-sheet"
  --edit-sheet channel.kicad_sch --edit-ref R111 --edit-value 1)
cp_expect_error("${res}" "${out}" "2" "invalid_input" "invalid_target"
  "reference on another sheet")
cp_assert_no_partial_output("${base}/wrong-sheet" "reference on another sheet")

# One reference that names two different symbols in two instances of the file
# is ambiguous, so no symbol is changed.
cp_shared_project("${base}/clash")
file(READ "${base}/clash/channel.kicad_sch" clash)
string(REPLACE "(reference \"TP202\")" "(reference \"R102\")" clash_new "${clash}")
if(clash_new STREQUAL clash)
  message(FATAL_ERROR "clash fixture did not change")
endif()
file(WRITE "${base}/clash/channel.kicad_sch" "${clash_new}")
cp_snapshot("${base}/clash" clash_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${base}/clash" --copy "${base}/clash-copy"
  --edit-sheet channel.kicad_sch --edit-ref R102 --edit-value 3k3)
cp_expect_error("${res}" "${out}" "2" "invalid_input" "invalid_target"
  "reference clash between instances")
cp_assert_no_partial_output("${base}/clash-copy" "reference clash")
cp_snapshot("${base}/clash" clash_after)
cp_assert_unchanged("${clash_before}" "${clash_after}" "clash source")

cp_snapshot("${base}/project" source_after)
cp_assert_unchanged("${source_before}" "${source_after}" "shared source")
message(STATUS "PASS installed_roundtrip_shared_sheets")
