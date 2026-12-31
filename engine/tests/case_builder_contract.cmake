# Required cross-translation-unit contract for the internal circuit graph
# builder. Both circuit_json.c and circuit_graph.c must compile against the
# single declaration in circuit_internal.h. GNU compilers also link a real
# caller with LTO type-mismatch diagnostics; other compilers use the shared
# forced-include compile-time contract without optional LTO plugins.
cmake_policy(SET CMP0054 NEW)

foreach(required SOURCE_DIR WORK COMPILER COMPILER_ID)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "case_builder_contract requires -D${required}=...")
  endif()
endforeach()
if(NOT DEFINED EXE_SUFFIX)
  message(FATAL_ERROR "case_builder_contract requires -DEXE_SUFFIX=...")
endif()

set(base "${WORK}/builder-contract")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

set(include_dir "${SOURCE_DIR}/engine/src")
set(circuit_json "${include_dir}/circuit_json.c")
set(circuit_graph "${include_dir}/circuit_graph.c")
set(circuit_values "${include_dir}/circuit_values.c")
set(json_scan "${include_dir}/json_scan.c")
set(text_source "${include_dir}/text.c")
set(contract_source "${SOURCE_DIR}/engine/tests/test_builder_contract.c")
set(internal_header "${include_dir}/circuit_internal.h")
set(contract_exe "${base}/copperline-builder-contract${EXE_SUFFIX}")

function(cp_builder_run label)
  execute_process(COMMAND ${ARGN}
    WORKING_DIRECTORY "${base}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 120)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${label} failed (${result}):\n${out}\n${err}")
  endif()
endfunction()

if(COMPILER_ID STREQUAL "MSVC")
  set(msvc_flags /nologo /std:c11 /W4 /WX /D_CRT_SECURE_NO_WARNINGS
    "/I${include_dir}")
  foreach(unit IN ITEMS circuit_json circuit_graph circuit_values)
    cp_builder_run("MSVC shared-header compile ${unit}"
      "${COMPILER}" ${msvc_flags} "/FI${internal_header}" /c "${${unit}}"
      "/Fo${base}/${unit}-header.obj")
  endforeach()
  cp_builder_run("MSVC real caller link"
    "${COMPILER}" ${msvc_flags} "${circuit_json}" "${circuit_graph}"
    "${circuit_values}"
    "${json_scan}" "${text_source}" "${contract_source}"
    "/Fe${contract_exe}" "/Fo${base}/")
  cp_builder_run("MSVC contract executable" "${contract_exe}")
  message(STATUS "PASS circuit_builder_contract")
else()
  set(strict_flags -std=c11 -Wall -Wextra -Wpedantic -Werror
    "-I${include_dir}")
  foreach(unit IN ITEMS circuit_json circuit_graph circuit_values)
    cp_builder_run("missing-prototype compile ${unit}"
      "${COMPILER}" ${strict_flags} -Wmissing-prototypes -Wstrict-prototypes
      -c "${${unit}}" -o "${base}/${unit}-prototype.o")
    cp_builder_run("shared-header compile ${unit}"
      "${COMPILER}" ${strict_flags} -include "${internal_header}"
      -c "${${unit}}" -o "${base}/${unit}-header.o")
  endforeach()
  if(COMPILER_ID STREQUAL "GNU")
    set(lto_flags -O2 -flto -Werror=lto-type-mismatch)
  else()
    set(lto_flags)
  endif()
  cp_builder_run("real caller link"
    "${COMPILER}" ${strict_flags} ${lto_flags}
    "${circuit_json}" "${circuit_graph}"
    "${circuit_values}" "${json_scan}" "${text_source}"
    "${contract_source}" -o "${contract_exe}")
  cp_builder_run("contract executable" "${contract_exe}")
  message(STATUS "PASS circuit_builder_contract")
endif()
