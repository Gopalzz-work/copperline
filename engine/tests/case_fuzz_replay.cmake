# Replay the saved parser fuzz corpus through the bounded fuzz harness.
# Fail when the corpus or a mode is empty, a replay crashes or times out, or
# the bounded oversized input path fails. The corpus is redistributable.
cmake_policy(SET CMP0054 NEW)
foreach(required FUZZ_EXE CORPUS_DIR SYNTHETIC_SHARE WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
if(NOT EXISTS "${FUZZ_EXE}" OR IS_DIRECTORY "${FUZZ_EXE}")
  message(FATAL_ERROR "Fuzz parser executable is missing: ${FUZZ_EXE}")
endif()
if(NOT IS_DIRECTORY "${CORPUS_DIR}")
  message(FATAL_ERROR "Fuzz replay corpus is missing: ${CORPUS_DIR}")
endif()
if(NOT EXISTS "${SYNTHETIC_SHARE}/template/sym-lib-table"
   OR NOT EXISTS "${SYNTHETIC_SHARE}/template/fp-lib-table")
  message(FATAL_ERROR "Synthetic KiCad library share fixture is incomplete: ${SYNTHETIC_SHARE}")
endif()

set(base "${WORK}/fuzz-replay")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

set(modes
  json-project
  json-profile
  json-scan
  circuit-json
  requirements-json
  sheet
  sheet-header
  adapter
  library-sym-table
  library-fp-table
  library-symbol
  library-footprint
  part-record
  part-binding
  klib-table
  klib-symbol
  klib-footprint
  mcp-message
  stock
  reference-design
  reference-binding
  part-import
  schematic-plan
  schematic-manifest
  schematic-sheet
  relayout-sheet
  rail-model
  netlist-xml
  rules-json
  expectation
  sheet-marks
  constraint-model
  system-scenario
  system-model
  system-variables
  system-series
  circuit-bench
  spice-model
  spice-raw
  variation-study
  variation-samples
  stress-model
  sheet-merge
  review-json
  decision-json
  drawings-sheet
  drawings-facts
  handoff-json
)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/CopperlineParts.cmake")
# The build sets this value. Only the build of the local verifier has 0.
if("$ENV{COPPERLINE_BOARD_PARTS}" STREQUAL "0")
  message(STATUS "NOT TESTED: the fuzz modes of engine/parts")
  set(CP_PART_FUZZ_MODES "")
endif()
list(APPEND modes ${CP_PART_FUZZ_MODES})
set(case_count 0)
set(mode_count 0)
foreach(mode IN LISTS modes)
  set(seed_dir "${CORPUS_DIR}/${mode}")
  if(NOT IS_DIRECTORY "${seed_dir}")
    message(FATAL_ERROR "Fuzz replay corpus mode is missing: ${mode}")
  endif()
  file(GLOB seed_files LIST_DIRECTORIES false RELATIVE "${seed_dir}"
    "${seed_dir}/*")
  list(SORT seed_files)
  list(LENGTH seed_files seed_count)
  if(seed_count EQUAL 0)
    message(FATAL_ERROR "Fuzz replay corpus mode is empty: ${mode}")
  endif()
  set(work_dir "${base}/work-${mode}")
  file(MAKE_DIRECTORY "${work_dir}")
  if(mode MATCHES "^library-")
    file(COPY "${SYNTHETIC_SHARE}/" DESTINATION "${work_dir}")
  endif()
  set(mode_cases 0)
  foreach(seed IN LISTS seed_files)
    set(seed_path "${seed_dir}/${seed}")
    execute_process(
      COMMAND "${FUZZ_EXE}" "${mode}" "${work_dir}"
      INPUT_FILE "${seed_path}"
      WORKING_DIRECTORY "${base}"
      RESULT_VARIABLE result
      OUTPUT_VARIABLE fuzz_out
      ERROR_VARIABLE fuzz_err
      TIMEOUT 20)
    if(NOT "${result}" STREQUAL "0")
      message(FATAL_ERROR
        "Fuzz replay failed: mode=${mode} seed=${seed} exit=${result}\n${fuzz_err}")
    endif()
    if(NOT "${fuzz_err}" STREQUAL "")
      message(FATAL_ERROR
        "Fuzz replay wrote diagnostics: mode=${mode} seed=${seed}\n${fuzz_err}")
    endif()
    math(EXPR case_count "${case_count}+1")
    math(EXPR mode_cases "${mode_cases}+1")
  endforeach()
  if(mode_cases EQUAL 0)
    message(FATAL_ERROR "No fuzz replay cases ran for mode: ${mode}")
  endif()
  math(EXPR mode_count "${mode_count}+1")
endforeach()

# The number at the end of this file is for the modes of the list above. The loop
# stops at the first mode of engine/parts that does not run.
list(LENGTH CP_PART_FUZZ_MODES parts_mode_count)
math(EXPR mode_count "${mode_count} - ${parts_mode_count}")

# The harness must bound input reads larger than its 1 MiB input budget.
string(REPEAT "{" 1048600 oversized_json)
file(WRITE "${base}/oversized.json" "${oversized_json}")
foreach(oversized_mode IN ITEMS json-project json-scan circuit-json
    requirements-json part-record klib-symbol klib-footprint mcp-message
    stock reference-design reference-binding
    part-import
    schematic-plan schematic-manifest schematic-sheet
    relayout-sheet rail-model netlist-xml
    rules-json expectation sheet-marks
    constraint-model
    circuit-bench spice-model spice-raw
    variation-study variation-samples
    stress-model
    system-scenario system-model system-variables system-series
    sheet-merge
    review-json decision-json
    drawings-sheet drawings-facts handoff-json)
  set(work_dir "${base}/work-${oversized_mode}")
  file(MAKE_DIRECTORY "${work_dir}")
  execute_process(
    COMMAND "${FUZZ_EXE}" "${oversized_mode}" "${work_dir}"
    INPUT_FILE "${base}/oversized.json"
    WORKING_DIRECTORY "${base}"
    RESULT_VARIABLE oversized_result
    OUTPUT_VARIABLE oversized_out
    ERROR_VARIABLE oversized_err
    TIMEOUT 20)
  if(NOT "${oversized_result}" STREQUAL "0")
    message(FATAL_ERROR
      "Oversized bounded input replay failed: mode=${oversized_mode} exit=${oversized_result}\n${oversized_err}")
  endif()
  if(NOT "${oversized_err}" STREQUAL "")
    message(FATAL_ERROR
      "Oversized bounded input replay wrote diagnostics: mode=${oversized_mode} ${oversized_err}")
  endif()
  math(EXPR case_count "${case_count}+1")
endforeach()

if(NOT mode_count EQUAL 48 OR case_count LESS 20)
  message(FATAL_ERROR
    "Fuzz replay did not run the required coverage: modes=${mode_count} cases=${case_count}")
endif()
message(STATUS "PASS fuzz_replay (${case_count} saved cases across ${mode_count} modes)")
message(STATUS "PASS fuzz_replay of engine/parts (${parts_mode_count} modes: ${CP_PART_FUZZ_MODES})")
