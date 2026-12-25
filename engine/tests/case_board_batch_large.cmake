# A board of more than 16 MiB, the limit of each other file of a project (#62).
# The command makes a preview. An interrupted apply is recovered, and a complete one is undone.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/board-batch-large")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/root")
cp_make_empty("${base}/root/amp")
cp_part_install("${base}/stub")
mcp_environment(environment "${base}/stub")
set(root "${base}/root")
set(board amp/amp.kicad_pcb)
file(COPY_FILE "${FIXTURES}/review/amp/amp.kicad_pro" "${root}/amp/amp.kicad_pro")
file(COPY_FILE "${FIXTURES}/review/amp/amp.kicad_sch" "${root}/amp/amp.kicad_sch")

function(run label)
  execute_process(COMMAND ${environment} "${CLI}" ${ARGN} WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "0" "${label}: ${out}")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A hash of 16 MiB needs 3 s with the sanitizers, and this test makes more than 40. There
# the board is small, and unit_board_batch_size has a large one.
set(lines 270000)
if("${SANITIZER_FLAGS}" MATCHES "-fsanitize")
  set(lines 100)
endif()
string(REPEAT "                                                               \n" ${lines} space)
cp_write_text("${root}/${board}" "(kicad_pcb
\t(version 20260206)
\t(generator \"pcbnew\")
\t(generator_version \"10.0\")
\t(general
\t\t(thickness 1.6)
\t)
\t(paper \"A4\")
\t(layers
\t\t(0 \"F.Cu\" signal)
\t\t(2 \"B.Cu\" signal)
\t\t(5 \"F.SilkS\" user)
\t)
\t(setup
\t)
${space}\t(embedded_fonts no)
)
")
unset(space)
file(SIZE "${root}/${board}" size)
# The old copy in blocks could read up to 16793600 bytes.
if(size LESS 16793601 AND lines EQUAL 270000)
  cp_fail("The board has only ${size} bytes")
endif()
file(SHA256 "${root}/${board}" before)
run("inspect" inspect "${board}")
string(JSON hash GET "${out}" board hash)
run("the preview" eval "${board}" --base "${hash}"
  --edit "{\"edit\":\"create\",\"type\":\"gr_line\",\"points_nm\":[[0,0],[1000000,0]],\"layer\":\"F.SilkS\",\"width_nm\":100000}")
string(JSON digest GET "${out}" digest)
# The apply stops after it moved the old board. The recovery puts the old bytes back.
execute_process(COMMAND ${environment} COPPERLINE_TEST_TX_STOP=10 "${FAULT_CLI}" tx-test-apply amp
    amp.copperline-preview/project WORKING_DIRECTORY "${root}"
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
cp_assert_eq("${result}" "99" "the stop: ${out}${err}")
set(now "")
if(EXISTS "${root}/${board}")
  file(SHA256 "${root}/${board}" now)
endif()
if(now STREQUAL before OR NOT EXISTS "${root}/amp.copperline/pending")
  cp_fail("The apply stopped before it moved the board")
endif()
run("the open transaction" tx amp)
string(JSON recover GET "${out}" transaction digest)
run("the recovery" tx amp --recover "${recover}")
file(SHA256 "${root}/${board}" now)
cp_assert_eq("${now}" "${before}" "the board after the recovery")
run("the apply" eval amp --apply "${digest}")
file(SHA256 "${root}/${board}" after)
file(SHA256 "${root}/amp.copperline-preview/project/amp.kicad_pcb" preview)
cp_assert_eq("${after}" "${preview}" "the board after the apply")
if(after STREQUAL before)
  cp_fail("The board did not change")
endif()
run("the checkpoint" tx amp --checkpoint 0002)
string(JSON recover GET "${out}" transaction digest)
run("the undo" tx amp --checkpoint 0002 --recover "${recover}")
file(SHA256 "${root}/${board}" now)
cp_assert_eq("${now}" "${before}" "the board after the undo")
# The commands that copy a project keep the limit of 16 MiB for a board, and change nothing.
if(lines EQUAL 270000)
  foreach(command IN ITEMS "roundtrip;amp;--copy;copy"
      "eval;amp;--edit-sheet;amp.kicad_sch;--edit-ref;R1;--edit-value;99k")
    execute_process(COMMAND ${environment} "${CLI}" ${command} WORKING_DIRECTORY "${root}"
      OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
    cp_assert_eq("${result}" "2" "${command}: ${out}${err}")
    cp_json_assert_eq("${out}" "limit_exceeded" "${command}: ${out}" error reason)
    file(SHA256 "${root}/${board}" now)
    cp_assert_eq("${now}" "${before}" "the board after ${command}")
    if(EXISTS "${root}/copy")
      cp_fail("${command} wrote a copy")
    endif()
  endforeach()
  # A proposal whose board changed from a small one. The merge cannot read the large one.
  foreach(copy IN ITEMS now old)
    file(MAKE_DIRECTORY "${root}/${copy}/amp")
    file(COPY_FILE "${root}/amp/amp.kicad_pro" "${root}/${copy}/amp/amp.kicad_pro")
    file(COPY_FILE "${root}/amp/amp.kicad_sch" "${root}/${copy}/amp/amp.kicad_sch")
    file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb"
      "${root}/${copy}/amp/amp.kicad_pcb")
  endforeach()
  execute_process(COMMAND ${environment} "${CLI}" eval now/amp --baseline old/amp
      --proposed amp --scope all WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
  cp_assert_eq("${result}" "2" "a proposal with a large board: ${out}${err}")
  cp_json_assert_eq("${out}" "limit_exceeded" "a proposal with a large board" error reason)
  cp_json_assert_match("${out}" "16 MiB" "the limit" error message)
endif()
message(STATUS "PASS installed_board_batch_large: ${size} bytes")
