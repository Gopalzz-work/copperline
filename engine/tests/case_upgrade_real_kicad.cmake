# Ticket #17 with the pinned KiCad 10. With EARLIER_KICAD_CLI, the case also makes
# a real upgrade from that build to the pinned one. The profile data of the build
# must then list both, and the case does not run without it.
cmake_policy(SET CMP0054 NEW)
set(real_case "upgrade-real")
set(NETS_EXE none)
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
set(amp "${base}/amp")

function(unchanged label)
  cp_snapshot("${amp}" now)
  cp_assert_unchanged("${original}" "${now}" "${label}")
endfunction()

# The preview, the adoption and the way back. Nothing changes the original.
# Without a recorded KiCad, the adoption needs --reviewed as the last argument.
function(complete_upgrade label file)
  if(ARGN)
    cp_json_assert_eq("${out}" "needs_review" "${label}" state)
  else()
    cp_json_assert_eq("${out}" "ready_for_confirmation" "${label}" state)
  endif()
  cp_json_assert_eq("${out}" "0" "${label}" changes rewritten_files)
  cp_json_assert_eq("${out}" "0" "${label}" comparison blocking)
  cp_json_assert_eq("${out}" "0" "${label}" comparison review)
  cp_json_assert_eq("${out}" "2" "${label}" comparison findings unchanged)
  string(JSON digest GET "${out}" digest)
  unchanged("${label}: preview")
  tool("${label}: adopt" 0 upgrade "${amp}" --adopt "${digest}"
    --output "${base}/copy" ${ARGN})
  cp_assert_file_equal("${amp}/${file}" "${base}/copy/${file}" "${label}: file")
  tool("${label}: back" 0 upgrade "${base}/copy" --back)
  cp_json_assert_eq("${out}" "original_ready" "${label}" state)
  tool("${label}: again" 0 upgrade "${base}/copy")
  cp_json_assert_eq("${out}" "up_to_date" "${label}" state)
  unchanged("${label}: adopted")
endfunction()

function(tool label status)
  copperline("${label}" "${status}" ${ARGN})
  set(out "${out}" PARENT_SCOPE)
endfunction()

file(COPY "${FIXTURES}/schematic-check/project/" DESTINATION "${amp}")
cp_snapshot("${amp}" original)
tool("no record" 3 upgrade "${amp}")
complete_upgrade("no record" bias.kicad_sch --reviewed)

# Nested sheets, a sheet with several instances and a library of the project (K3).
file(REMOVE_RECURSE "${amp}" "${base}/copy" "${amp}.copperline-upgrade")
file(COPY "${FIXTURES}/connectivity-mini/" DESTINATION "${amp}")
cp_snapshot("${amp}" original)
tool("local library" 3 upgrade "${amp}")
complete_upgrade("local library" connectivity-local.kicad_sym --reviewed)

if(DEFINED EARLIER_KICAD_CLI AND NOT "${EARLIER_KICAD_CLI}" STREQUAL "")
  function(with_cli cli label status)
    cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env ${cli}
      "KICAD_SHARE=" "COPPERLINE_KICAD_TIMEOUT_MS=60000" "${CLI}" ${ARGN})
    cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
    set(out "${out}" PARENT_SCOPE)
  endfunction()
  # Both installations are on the path, as for a user with two of them.
  function(tool label status)
    get_filename_component(new "${REAL_KICAD_CLI}" DIRECTORY)
    get_filename_component(old "${EARLIER_KICAD_CLI}" DIRECTORY)
    string(REPLACE ";" "\\;" path_env
      "PATH=${new}${CP_PATH_SEP}${old}${CP_PATH_SEP}$ENV{PATH}")
    with_cli("KICAD_CLI=;${path_env}" "${label}" "${status}" ${ARGN})
    set(out "${out}" PARENT_SCOPE)
  endfunction()
  file(REMOVE_RECURSE "${amp}" "${base}/copy" "${amp}.copperline-upgrade")
  with_cli("KICAD_CLI=${EARLIER_KICAD_CLI}" "record" 0 roundtrip
    "${FIXTURES}/schematic-check/project" --copy "${amp}" --toolchain-only)
  cp_snapshot("${amp}" original)
  tool("two builds" 0 upgrade "${amp}")
  cp_json_assert_eq("${out}" "recorded_toolchain" "two builds" comparison evidence)
  string(JSON old_version GET "${out}" source_toolchain version)
  string(JSON new_version GET "${out}" target_toolchain version)
  if(NOT old_version VERSION_LESS new_version)
    cp_fail("two builds: ${old_version} is not before ${new_version}")
  endif()
  complete_upgrade("two builds" bias.kicad_sch)
  message(STATUS "Upgraded from KiCad ${old_version} to ${new_version}")
endif()
message(STATUS "PASS installed_upgrade_real_kicad")
