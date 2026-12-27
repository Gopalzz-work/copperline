# A review can have a board of more than 16 MiB as an input and as the evidence of a
# result (#62). Another file of this size is refused.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/board-batch-review")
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

file(COPY "${FIXTURES}/review/" DESTINATION "${root}/review")
# The hash of a file reads up to 32 KiB more than the limit, so the file is larger than that.
string(REPEAT "                                                               \n" 263000 space)
cp_write_text("${root}/review/board.kicad_pcb" "${space}")
unset(space)
file(SHA256 "${root}/review/board.kicad_pcb" hash)
file(READ "${root}/review/amp.review.json" text)
string(JSON text SET "${text}" inputs 2
  "{\"id\": \"board-file\", \"kind\": \"part\", \"path\": \"board.kicad_pcb\"}")
string(JSON evidence SET "${text}" results 0 evidence
  "{\"path\": \"board.kicad_pcb\", \"sha256\": \"${hash}\"}")
cp_write_text("${root}/review/amp.review.json" "${evidence}")
run("a review of a large board" review review/amp.review.json)
string(REGEX MATCHALL "${hash}" found "${out}")
list(LENGTH found count)
if(count LESS 2)
  cp_fail("The review has the hash of the large board ${count} times, not as input and evidence: ${out}")
endif()
# Another file of this size is refused, and the message has both limits.
file(RENAME "${root}/review/board.kicad_pcb" "${root}/review/board.txt")
foreach(kind IN ITEMS input evidence)
  set(changed "${text}")
  if(kind STREQUAL "evidence")
    set(changed "${evidence}")
    string(JSON changed REMOVE "${changed}" inputs 2)
  endif()
  string(REPLACE "board.kicad_pcb" "board.txt" changed "${changed}")
  cp_write_text("${root}/review/amp.review.json" "${changed}")
  execute_process(COMMAND ${environment} "${CLI}" review review/amp.review.json
    WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
  cp_assert_eq("${result}" "2" "a large file as ${kind}: ${out}${err}")
  cp_json_assert_eq("${out}" "unreadable_${kind}" "a large file as ${kind}" error reason)
  cp_json_assert_match("${out}" "16 MiB .128 MiB for a board." "a large file as ${kind}" error message)
endforeach()
message(STATUS "PASS installed_board_batch_review")
