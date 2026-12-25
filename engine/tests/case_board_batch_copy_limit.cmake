# The commands that copy a project keep the limit of 16 MiB for a board (#62). A refused
# one names the limit, the board and its size, writes no copy, and keeps the project and
# each earlier preview. installed_relayout and installed_versions_upgrade have the same check.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/board-batch-copy-limit")
set(root "${base}/root")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${root}")
cp_part_install("${base}/stub")
mcp_environment(environment "${base}/stub")

function(run label)
  execute_process(COMMAND ${environment} "${CLI}" ${ARGN} WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "0" "${label}: ${out}")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A preview with one new line on the board.
function(make_preview project)
  run("inspect" inspect "${project}/amp.kicad_pcb")
  string(JSON hash GET "${out}" board hash)
  run("the preview" eval "${project}/amp.kicad_pcb" --base "${hash}"
    --edit "{\"edit\":\"create\",\"type\":\"gr_line\",\"points_nm\":[[0,0],[1000000,0]],\"layer\":\"F.SilkS\",\"width_nm\":100000}")
endfunction()

function(refused project)
  cp_snapshot("${root}/${project}" old_project)
  cp_snapshot("${root}/${project}.copperline-preview" old_preview)
  execute_process(COMMAND ${environment} "${CLI}" ${ARGN} WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
  cp_assert_eq("${result}" "2" "${ARGN}: ${out}${err}")
  cp_json_assert_eq("${out}" "limit_exceeded" "${ARGN}: ${out}" error reason)
  cp_json_assert_match("${out}" "amp.kicad_pcb' has ${size} bytes.*16777216 bytes .16 MiB. for each file"
    "${ARGN}: the limit" error message)
  cp_snapshot("${root}/${project}" now)
  cp_assert_unchanged("${old_project}" "${now}" "${ARGN}: the project")
  cp_snapshot("${root}/${project}.copperline-preview" now)
  cp_assert_unchanged("${old_preview}" "${now}" "${ARGN}: the earlier preview")
  if(old_preview STREQUAL "" OR EXISTS "${root}/copy" OR EXISTS "${root}/${project}.copperline-upgrade")
    cp_fail("${ARGN}: no earlier preview, or a copy")
  endif()
endfunction()

foreach(copy IN ITEMS large now old)
  file(MAKE_DIRECTORY "${root}/${copy}/amp")
  foreach(file IN ITEMS amp.kicad_pro amp.kicad_sch)
    file(COPY_FILE "${FIXTURES}/review/amp/${file}" "${root}/${copy}/amp/${file}")
  endforeach()
  file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb"
    "${root}/${copy}/amp/amp.kicad_pcb")
endforeach()
# The preview has the large board too. With the sanitizers this is too slow, so there the
# board becomes large after it.
string(REPEAT "                                                               \n" 270000 space)
if("${SANITIZER_FLAGS}" MATCHES "-fsanitize")
  make_preview(large/amp)
  file(APPEND "${root}/large/amp/amp.kicad_pcb" "${space}")
else()
  file(APPEND "${root}/large/amp/amp.kicad_pcb" "${space}")
  make_preview(large/amp)
endif()
unset(space)
make_preview(now/amp)
file(SIZE "${root}/large/amp/amp.kicad_pcb" size)
if(size LESS 16777217)
  cp_fail("The board has only ${size} bytes")
endif()

refused(large/amp roundtrip large/amp --copy copy)
refused(large/amp upgrade large/amp)
refused(large/amp eval large/amp --edit-sheet amp.kicad_sch --edit-ref R1 --edit-value 99k)
refused(large/amp eval large/amp --baseline old/amp --proposed now/amp --scope all)
refused(now/amp eval now/amp --baseline old/amp --proposed large/amp --scope all)
refused(now/amp eval now/amp --baseline large/amp --proposed old/amp --scope all)

message(STATUS "PASS installed_board_batch_copy_limit: ${size} bytes")
