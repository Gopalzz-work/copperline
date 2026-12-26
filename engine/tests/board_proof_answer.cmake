# Tell a finished proof of "check board --report full" from another answer. A
# refusal has the verdict "not_checked" too, for example when KiCad starts too
# slowly, but it is not a result of the board.
cmake_policy(SET CMP0054 NEW)

# out gets the reason why the answer is not a finished proof. It is empty for a
# finished proof. status is the exit code of the command.
function(cp_proof_fault out status json)
  set(fault "")
  string(JSON reason ERROR_VARIABLE no_error GET "${json}" error reason)
  string(JSON schema ERROR_VARIABLE no_schema GET "${json}" schema)
  string(JSON verdict ERROR_VARIABLE no_verdict GET "${json}" verdict)
  string(JSON problems ERROR_VARIABLE no_problems TYPE "${json}" problems)
  set(expected 3)
  if(verdict STREQUAL "pass")
    set(expected 0)
  endif()
  if(no_error STREQUAL "NOTFOUND")
    set(fault "refused: ${reason}")
  elseif(NOT schema STREQUAL "copperline.board-proof.v1")
    set(fault "not a proof")
  elseif(NOT verdict MATCHES "^(pass|fail|not_checked)$")
    set(fault "unknown verdict")
  elseif(NOT status STREQUAL "${expected}")
    set(fault "exit code with ${verdict}")
  elseif(NOT problems STREQUAL "ARRAY")
    set(fault "no problems")
  endif()
  set(${out} "${fault}" PARENT_SCOPE)
endfunction()
