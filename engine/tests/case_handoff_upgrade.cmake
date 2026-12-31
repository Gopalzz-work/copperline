# K1 to K4 on fixtures/panel, for case_handoff_real.cmake: nested sheets, a part
# with several units, and symbols of the project. Both builds are installed.
cmake_policy(SET CMP0054 NEW)
get_filename_component(new_bin "${REAL_KICAD_CLI}" DIRECTORY)
get_filename_component(old_bin "${EARLIER_KICAD_CLI}" DIRECTORY)
set(both "${CMAKE_COMMAND}" -E env ${no_network} "KICAD_CLI=" "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS=60000"
  "PATH=${new_bin}${CP_PATH_SEP}${old_bin}${CP_PATH_SEP}$ENV{PATH}")
set(only_old "${CMAKE_COMMAND}" -E env ${no_network} "KICAD_SHARE="
  "KICAD_CLI=${EARLIER_KICAD_CLI}" "PATH=${base}/empty")
set(only_new "${CMAKE_COMMAND}" -E env ${no_network} "KICAD_SHARE="
  "KICAD_CLI=" "PATH=${new_bin}")
set(old "${base}/old/panel")

function(refuse environment label status reason)
  run("${environment}" "${label}" "${status}" ${ARGN})
  cp_json_assert_off("${out}" "${label}" ok)
  cp_json_assert_eq("${out}" "${reason}" "${label}" error reason)
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(old_kicad label)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "KICAD_CONFIG_HOME=${base}/profile"
    "KICAD10_SYMBOL_DIR=${REAL_KICAD_SHARE}/symbols"
    "KICAD10_FOOTPRINT_DIR=${REAL_KICAD_SHARE}/footprints"
    "${EARLIER_KICAD_CLI}" ${ARGN})
  cp_assert_eq("${result}" "0" "${label}: earlier KiCad (${err}) ${out}")
endfunction()

# A project that the earlier KiCad saved and that records this build.
run(real "generate" 0 generate schematic "${panel}/panel.plan.json" --output
  "${base}/made")
run(real "rules" 0 generate constraints "${panel}/panel.constraints.json"
  --project "${base}/made" --output "${base}/rules")
file(COPY "${base}/rules/panel.kicad_pro" "${base}/rules/panel.kicad_dru"
  DESTINATION "${base}/made")
file(REMOVE "${base}/made/copperline-toolchain.json")
file(GLOB sheets "${base}/made/*.kicad_sch")
foreach(sheet IN LISTS sheets)
  old_kicad("save" sch upgrade --force "${sheet}")
endforeach()
file(REMOVE "${base}/made/panel.kicad_prl")
file(MAKE_DIRECTORY "${base}/old")
run(only_old "record" 0 roundtrip "${base}/made" --copy "${old}"
  --toolchain-only)

file(READ "${old}/copperline-toolchain.json" text)
string(JSON old_version GET "${text}" build version)

# K1: the recorded build wins, also with another build first and at another
# place. Without it, there is an instruction and no other build.
run(both "K1" 0 inspect "${old}")
file(RENAME "${base}/old" "${base}/other")
run(both "K1: moved" 0 inspect "${base}/other/panel")
cp_json_assert_eq("${out}" "recorded_profile" "K1" toolchain selection_reason)
cp_json_assert_eq("${out}" "${old_version}" "K1" toolchain selected version)
file(RENAME "${base}/other" "${base}/old")
refuse(only_new "K1: missing" 7 recorded_missing inspect "${old}")

# A decision for the original.
cp_review_place("${base}/old" panel panel)
cp_review_decide("${base}/old/panel.review.json" approve part-u1 schematic)
cp_snapshot("${base}/old" original)

# K2 and K3: the preview.
run(both "K3: preview" 0 upgrade "${old}")
cp_json_assert_eq("${out}" "ready_for_confirmation" "preview" state)
cp_json_assert_eq("${out}" "0" "K2: files" changes rewritten_files)
cp_json_assert_eq("${out}" "recorded_toolchain" "K3" comparison evidence)
cp_json_assert_eq("${out}" "no_design_change" "K3" comparison verdict)
foreach(pair IN ITEMS sheets=6 components=30 pins=82 blocking=0 review=0)
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 key)
  list(GET pair 1 value)
  cp_json_assert_eq("${out}" "${value}" "K3: ${key}" comparison ${key})
endforeach()
cp_review_effects(found "${out}" 4 decisions)
cp_assert_eq("${found}" "part-u1=unchanged;schematic=obsolete" "K4: decisions")
string(JSON digest GET "${out}" digest)
cp_json_assert_eq("${out}" "${old_version}" "K2" source_toolchain version)
string(JSON new_version GET "${out}" target_toolchain version)
file(WRITE "${base}/upgrade-report.json" "${out}")

# K4: each refused adoption leaves the original and makes no copy.
string(REPEAT "0" 64 other)
refuse(both "K4: other digest" 4 digest_mismatch upgrade "${old}" --adopt
  "${other}" --output "${base}/copy")
file(READ "${old}/power.kicad_sch" text)
file(APPEND "${old}/power.kicad_sch" "\n")
refuse(both "K4: old preview" 4 stale_preview upgrade "${old}" --adopt
  "${digest}" --output "${base}/copy")
file(WRITE "${old}/power.kicad_sch" "${text}")
refuse(only_new "K4: missing build" 4 toolchain_changed upgrade "${old}" --adopt
  "${digest}" --output "${base}/copy")
foreach(place IN ITEMS "${old}|stale_preview"
    "${old}.copperline-upgrade/project|preview_changed")
  string(REPLACE "|" ";" place "${place}")
  list(GET place 0 directory)
  list(GET place 1 reason)
  set(library "${directory}/Copperline_Local.kicad_sym")
  file(READ "${library}" text)
  file(REMOVE "${library}")
  refuse(both "K4: missing library" 4 "${reason}" upgrade "${old}" --adopt
    "${digest}" --output "${base}/copy")
  # Another number of one pin is another pin map.
  string(REPLACE "(number \"4\"" "(number \"5\"" changed "${text}")
  if(changed STREQUAL text)
    cp_fail("the library has no pin 4")
  endif()
  file(WRITE "${library}" "${changed}")
  refuse(both "K4: other pin map" 4 "${reason}" upgrade "${old}" --adopt
    "${digest}" --output "${base}/copy")
  file(WRITE "${library}" "${text}")
endforeach()
cp_assert_absent("${base}/copy" "K4")
cp_snapshot("${base}/old" found)
string(REGEX REPLACE "[^\n]*copperline-upgrade[^\n]*\n" "" found "${found}")
cp_assert_eq("${found}" "${original}" "K4: the original")

# The adoption with the digest, and the way back.
run(both "adopt" 0 upgrade "${old}" --adopt "${digest}" --output "${base}/copy")
cp_json_assert_eq("${out}" "adopted" "adopt" state)
run(both "back" 0 upgrade "${base}/copy" --back)
cp_json_assert_eq("${out}" "original_ready" "back" state)
cp_snapshot("${old}" kept)
run(only_old "the original opens" 0 inspect "${old}")
old_kicad("the original opens" sch export netlist --format kicadxml --output
  "${base}/netlist.xml" "${old}/panel.kicad_sch")
file(REMOVE "${old}/panel.kicad_prl")
cp_snapshot("${old}" found)
cp_assert_unchanged("${kept}" "${found}" "the original")

# A person adds a note. The package of this project has the note, new evidence and
# no decision.
file(READ "${base}/copy/power.kicad_sch" text)
string(FIND "${text}" ")" end REVERSE)
string(SUBSTRING "${text}" 0 ${end} text)
file(WRITE "${base}/copy/power.kicad_sch" "${text}\t(text \"Note of a person\"
\t\t(exclude_from_sim no)
\t\t(at 150 150 0)
\t\t(effects (font (size 1.27 1.27)))
\t\t(uuid \"5b0e7f0a-0d0c-4a68-9d7e-2f1f2ad10001\")
\t)
)
")
# KiCad writes the project file again and can add members to it. The rules stay.
file(READ "${base}/copy/panel.kicad_pro" text)
string(JSON text SET "${text}" net_settings classes 1 tuning_profile "\"\"")
string(JSON text SET "${text}" net_settings classes 1 pcb_color
  "\"rgba(0, 0, 0, 0.000)\"")
file(WRITE "${base}/copy/panel.kicad_pro" "${text}")
make_package("upgraded" ON "${panel}" "-DPROJECT=${base}/copy")
expect_complete("upgraded")
file(READ "${package}/handoff.json" list)
foreach(i RANGE 2)
  cp_json_assert_eq("${list}" "open" "upgraded: decisions" decisions ${i}
    state)
endforeach()
cp_assert_absent("${package}/panel.decisions" "upgraded")
cp_assert_file_equal("${base}/copy/power.kicad_sch"
  "${package}/panel/power.kicad_sch" "edit of a person")
file(READ "${package}/drawings/drawings/sheet-06.svg" text)
string(FIND "${text}" "Note of a person" at)
if(at EQUAL -1)
  cp_fail("the drawing does not have the edit of the person")
endif()
file(READ "${package}/panel/copperline-toolchain.json" text)
cp_json_assert_eq("${text}" "${new_version}" "upgraded" build version)
message(STATUS "Upgraded from KiCad ${old_version} to ${new_version}: ${digest}")
