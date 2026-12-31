# "check board" makes private copies of the project. They must not be in the
# libraries of an installed KiCad, as those of each other check (#140).
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/board_proof_helpers.cmake")
set(workdir "${base}/cwd")
set(search_share "")
cp_stub_cli(cli "${base}/stub")
set(board "${base}/project/proof.kicad_pcb")
fresh()
file(COPY "${base}/project/" DESTINATION "${base}/earlier")
set(earlier --baseline "${base}/earlier/proof.kicad_pcb")

# Older installations stop nothing, and their libraries get no copy.
cp_old_kicads("${base}")
cp_beside_old("board" 0 check board "${board}")
cp_beside_old("board and earlier state" 0 check board "${board}" ${earlier})
set(temporary "${base}/old-kicad-7/share/kicad")
cp_run_search("${OLD_PATH}" "${cli}" check board "${board}")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "invalid_destination"
  "a copy beside an old version")
cp_json_assert_eq("${out}" "temporary_directory" "check of the refusal" error check)
cp_json_assert_match("${out}" "libraries" "limit of the refusal" error limit)

# KICAD_SHARE does not remove the protection of the own libraries. Without it, the
# version call already refuses the directory for temporary files.
file(COPY "${base}/stub/share/kicad/" DESTINATION "${base}/other-share")
set(temporary "${base}/stub/share/kicad")
cp_snapshot("${temporary}" share_before)
foreach(search_share "" "${base}/other-share")
  set(reason invalid_destination)
  if(search_share STREQUAL "")
    set(reason probe_failed)
  endif()
  cp_run_search("${base}/empty" "${cli}" check board "${board}")
  cp_json_assert_eq("${out}" "${reason}" "KICAD_SHARE '${search_share}': ${out}"
    error reason)
  cp_json_assert_eq("${out}" "not_checked" "KICAD_SHARE '${search_share}'" verdict)
endforeach()
cp_snapshot("${temporary}" share_after)
cp_assert_unchanged("${share_before}" "${share_after}" "the own libraries")

# If the search is not complete, not all libraries are known.
set(search_share "")
set(temporary "${base}/tmp")
cp_install_stub("${base}/hidden-kicad" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
foreach(name IN LISTS UNREAD_NAMES)
  foreach(temporary "${base}/tmp" "${base}/hidden-kicad/share/kicad")
    set(label "search ${name}, temporary files in ${temporary}")
    cp_refuse_search("${label}" "${UNREAD_${name}}" "${cli}" check board
      "${board}")
    cp_json_assert_eq("${out}" "kicad_search" "${label}: check" error check)
    cp_json_assert_match("${out}" "docs/inspect-cli[.]md" "${label}: limit"
      error limit)
    file(GLOB left "${temporary}/copperline*")
    cp_assert_eq("${left}" "" "${label}: private copies")
  endforeach()
endforeach()
message(STATUS "PASS installed_board_proof_libraries")
