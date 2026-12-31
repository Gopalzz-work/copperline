# The preview of a board batch protects the libraries of each installed KiCad, as
# each other command that writes a project (#140). The helpers have the setups.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/libraries")
set(project "${base}/amp")
set(board "${project}/amp.kicad_pcb")
set(preview "${project}.copperline-preview")
set(workdir "${base}/cwd")
set(temporary "${base}/tmp")
set(search_share "")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${workdir}" "${temporary}" "${project}")
set(commit "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/stub" "10.0.8" "${commit}")
cp_install_stub("${base}/hidden-kicad" "10.0.8" "${commit}")
cp_stub_cli(cli "${base}/stub")

file(WRITE "${project}/amp.kicad_pro"
  "{\"board\": {\"design_settings\": {\"rules\": {\"min_clearance\": 0.1}}}, \"meta\": {\"version\": 3}}\n")
file(WRITE "${project}/amp.kicad_sch"
  "(kicad_sch (version 20260306) (generator \"x\") (uuid \"11111111-1111-4111-8111-111111111111\"))\n")
file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb" "${board}")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${project}/copperline-toolchain.json")
cp_run_search("${base}/stub/bin" "${cli}" inspect "${board}")
cp_assert_eq("${result}" "0" "inspect: ${out}")
string(JSON hash GET "${out}" board hash)
set(edit --base "${hash}" --edit
  "{\"edit\":\"lock\",\"uuid\":\"c0b0a1d0-0000-4000-8000-00000000007a\"}")
cp_snapshot("${project}" project_before)
cp_snapshot("${base}/hidden-kicad" hidden_before)

# An incomplete search does not know all libraries, so each place is refused, also
# the default one. The report has the rule of this error.
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
foreach(name IN LISTS UNREAD_NAMES)
  foreach(output "${base}/hidden-kicad/share/kicad/new" "${base}/new" "")
    set(label "search ${name}, preview '${output}'")
    set(place --preview "${output}")
    if(output STREQUAL "")
      set(place "")
    endif()
    cp_refuse_search("${label}" "${UNREAD_${name}}" "${cli}" eval "${board}"
      ${edit} ${place})
    cp_json_assert_eq("${out}" "kicad" "${label}: check" error check)
    cp_json_assert_match("${out}" "1024 entries" "${label}: limit" error limit)
    foreach(directory "${output}" "${preview}")
      if(NOT directory STREQUAL "")
        cp_assert_absent("${directory}" "${label}")
      endif()
    endforeach()
  endforeach()
endforeach()

# A complete search finds the libraries.
cp_run_search("${base}/hidden-kicad/bin" "${cli}" eval "${board}" ${edit}
  --preview "${base}/hidden-kicad/share/kicad/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "invalid_preview"
  "complete search")
cp_snapshot("${base}/hidden-kicad" hidden_after)
cp_assert_unchanged("${hidden_before}" "${hidden_after}"
  "libraries of the other installation")
cp_protect_installations("${base}" "${base}/stub" invalid_preview
  eval "${board}" ${edit} --preview OUTPUT)
cp_in_user_directory("${base}" "${base}/stub" "${project}" invalid_preview
  eval PROJECT/amp.kicad_pcb ${edit} --preview OUTPUT)
cp_snapshot("${project}" project_after)
cp_assert_unchanged("${project_before}" "${project_after}" "the previews")

# The comparison writes nothing, and the apply writes only into the project and
# beside it. They need no complete search.
set(search_share "")
cp_run_search("${base}/stub/bin" "${cli}" eval "${board}" ${edit})
cp_assert_eq("${result}" "0" "preview: ${out}")
string(JSON digest GET "${out}" digest)
cp_run_search("${UNREAD_entry_1025}" "${cli}" eval "${board}" --compare
  "${preview}")
cp_assert_eq("${result}" "0" "comparison with an incomplete search: ${out}")
cp_run_search("${UNREAD_entry_1025}" "${cli}" eval "${project}" --apply
  "${digest}")
cp_assert_eq("${result}" "0" "apply with an incomplete search: ${out}")
cp_json_assert_eq("${out}" "applied" "apply with an incomplete search" state)
message(STATUS "PASS installed_board_batch_libraries")
