# A board of more than 16 MiB, the limit of each other file of a project (#62).
# The command makes a preview, the person applies it, and the checkpoint has the old bytes.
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

string(REPEAT "                                                               \n" 270000 space)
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
if(size LESS 16793601)
  cp_fail("The board has only ${size} bytes")
endif()
file(SHA256 "${root}/${board}" before)
run("inspect" inspect "${board}")
string(JSON hash GET "${out}" board hash)
run("the preview" eval "${board}" --base "${hash}"
  --edit "{\"edit\":\"create\",\"type\":\"gr_line\",\"points_nm\":[[0,0],[1000000,0]],\"layer\":\"F.SilkS\",\"width_nm\":100000}")
string(JSON digest GET "${out}" digest)
run("the apply" eval amp --apply "${digest}")
file(SHA256 "${root}/${board}" after)
file(SHA256 "${root}/amp.copperline-preview/project/amp.kicad_pcb" preview)
cp_assert_eq("${after}" "${preview}" "the board after the apply")
if(after STREQUAL before)
  cp_fail("The board did not change")
endif()
# An undo reads these bytes. It takes 10 s more in a debug build, so it is not here.
file(SHA256 "${root}/amp.copperline/0001/before/0000" saved)
cp_assert_eq("${saved}" "${before}" "the old board in the checkpoint")
message(STATUS "PASS installed_board_batch_large: ${size} bytes")
