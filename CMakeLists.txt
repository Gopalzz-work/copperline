cmake_minimum_required(VERSION 3.22)

# A build without a stated type is the build that the README describes. The
# local verifier states no type and limits the time of the complete test suite.
get_property(_cp_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _cp_multi_config AND NOT CMAKE_BUILD_TYPE
   AND "$ENV{CMAKE_BUILD_TYPE}" STREQUAL "")
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

project(copperline VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
  add_compile_options(/W4 /WX)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
    -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla)
endif()

if(WIN32)
  set(COPPERLINE_PLATFORM_SOURCE engine/src/platform/win32.c
    engine/src/platform/stop_win32.c)
else()
  set(COPPERLINE_PLATFORM_SOURCE engine/src/platform/posix.c
    engine/src/platform/stop_posix.c)
  if(APPLE)
    set_source_files_properties(${COPPERLINE_PLATFORM_SOURCE}
      PROPERTIES COMPILE_DEFINITIONS "_DARWIN_C_SOURCE")
  else()
    set(COPPERLINE_POSIX_DEFS "_XOPEN_SOURCE=700")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      list(APPEND COPPERLINE_POSIX_DEFS "_GNU_SOURCE" "COPPERLINE_PLATFORM_LINUX=1")
    endif()
    set_source_files_properties(${COPPERLINE_PLATFORM_SOURCE}
      PROPERTIES COMPILE_DEFINITIONS "${COPPERLINE_POSIX_DEFS}")
  endif()
endif()

set(COPPERLINE_CIRCUIT_SOURCES
  engine/src/json_scan.c
  engine/src/circuit_json.c
  engine/src/circuit_graph.c
  engine/src/circuit_values.c
  engine/src/circuit_inspect.c
  engine/src/circuit_report.c)

set(COPPERLINE_CORE_SOURCES
  engine/src/text.c
  engine/src/json_parse.c
  engine/src/sexpr.c
  engine/src/kicad_adapter.c
  engine/src/toolchain.c
  engine/src/toolchain_cache.c
  engine/src/inspect.c
  engine/src/roundtrip.c
  ${COPPERLINE_CIRCUIT_SOURCES}
  engine/src/report.c
  engine/src/requirements.c
  engine/src/requirements_units.c
  engine/src/requirements_eval.c
  engine/src/requirements_trace.c
  engine/src/requirements_json.c
  engine/src/requirements_operation.c
  engine/src/requirements_report.c
  engine/src/requirements_input.c
  engine/src/requirements_cli.c
  engine/src/json_tree.c
  engine/src/json_write.c
  engine/src/part_record.c
  engine/src/part_check.c
  engine/src/sexpr_walk.c
  engine/src/kicad_library.c
  engine/src/part_match.c
  engine/src/part_binding.c
  engine/src/part_search.c
  engine/src/part_resolve.c
  engine/src/part_report.c
  engine/src/part_cli.c
  engine/src/rail_math.c
  engine/src/rail_model.c
  engine/src/rail_join.c
  engine/src/rail_load.c
  engine/src/rail_inputs.c
  engine/src/rail_eval.c
  engine/src/rail_figures.c
  engine/src/rail_budget.c
  engine/src/rail_requirements.c
  engine/src/rail_signal.c
  engine/src/rail_order.c
  engine/src/rail_text.c
  engine/src/rail_report.c
  engine/src/rail_cli.c
  engine/src/pcb_read.c
  engine/src/pcb_model.c
  engine/src/pcb_math.c
  engine/src/pcb_load.c
  engine/src/pcb_join.c
  engine/src/pcb_trace.c
  engine/src/pcb_width.c
  engine/src/pcb_spacing.c
  engine/src/pcb_eval.c
  engine/src/pcb_nets.c
  engine/src/pcb_rules.c
  engine/src/pcb_files.c
  engine/src/pcb_text.c
  engine/src/pcb_report.c
  engine/src/pcb_cli.c
  engine/src/stress_math.c
  engine/src/stress_read.c
  engine/src/stress_model.c
  engine/src/stress_join.c
  engine/src/stress_load.c
  engine/src/stress_eval.c
  engine/src/stress_values.c
  engine/src/stress_ambient.c
  engine/src/stress_part.c
  engine/src/stress_network.c
  engine/src/stress_guard.c
  engine/src/stress_fault.c
  engine/src/stress_expose.c
  engine/src/stress_scope.c
  engine/src/stress_text.c
  engine/src/stress_report.c
  engine/src/stress_cli.c
  engine/src/uuid.c
  engine/src/library_guard.c
  engine/src/library_convert.c
  engine/src/schem_text.c
  engine/src/schem_plan.c
  engine/src/schem_values.c
  engine/src/schem_model.c
  engine/src/symbol_children.c
  engine/src/schem_define.c
  engine/src/schem_source.c
  engine/src/schem_generate.c
  engine/src/schem_diff.c
  engine/src/schem_previous.c
  engine/src/schem_parts.c
  engine/src/schem_layout.c
  engine/src/schem_body.c
  engine/src/schem_arrange.c
  engine/src/schem_layout_plan.c
  engine/src/schem_layout_simple.c
  engine/src/schem_layout_detail.c
  engine/src/schem_layout_bank.c
  engine/src/schem_layout_sides.c
  engine/src/schem_layout_index.c
  engine/src/schem_layout_notes.c
  engine/src/schem_layout_flow.c
  engine/src/schem_layout_route.c
  engine/src/schem_layout_side.c
  engine/src/schem_layout_path.c
  engine/src/schem_layout_check.c
  engine/src/schem_layout_overview.c
  engine/src/schem_overview.c
  engine/src/schem_overview_order.c
  engine/src/schem_overview_index.c
  engine/src/schem_overview_parts.c
  engine/src/schem_overview_plan.c
  engine/src/schem_write.c
  engine/src/sheet_read.c
  engine/src/sheet_nets.c
  engine/src/sheet_reuse.c
  engine/src/schem_verify.c
  engine/src/schem_files.c
  engine/src/schem_report.c
  engine/src/schem_run.c
  engine/src/schem_cli.c
  engine/src/relayout_map.c
  engine/src/relayout_blocks.c
  engine/src/relayout_groups.c
  engine/src/relayout_select.c
  engine/src/relayout_place.c
  engine/src/relayout_files.c
  engine/src/relayout_report.c
  engine/src/relayout_run.c
  engine/src/relayout_cli.c
  engine/src/index_sort.c
  engine/src/snapshot.c
  engine/src/xml_read.c
  engine/src/netlist_read.c
  engine/src/json_pull.c
  engine/src/erc_report.c
  engine/src/snapshot_compare.c
  engine/src/finding_compare.c
  engine/src/sheet_marks.c
  engine/src/expectation.c
  engine/src/schem_expect.c
  engine/src/kicad_run.c
  engine/src/check_side.c
  engine/src/check_rules.c
  engine/src/sheet_pins.c
  engine/src/net_names.c
  engine/src/finding_state.c
  engine/src/net_graph.c
  engine/src/net_sheet.c
  engine/src/net_state.c
  engine/src/net_bus.c
  engine/src/label_pairs.c
  engine/src/object_inputs.c
  engine/src/project_inputs.c
  engine/src/symbol_inputs.c
  engine/src/rule_inputs.c
  engine/src/net_members.c
  engine/src/symbol_pins.c
  engine/src/check_files.c
  engine/src/check.c
  engine/src/check_verdict.c
  engine/src/check_report.c
  engine/src/check_cli.c
  engine/src/sim_result.c
  engine/src/sim_report.c
  engine/src/sim_tool.c
  engine/src/sim_decimal.c
  engine/src/system_read.c
  engine/src/system_scenario.c
  engine/src/system_scenario_tests.c
  engine/src/system_bind.c
  engine/src/system_source.c
  engine/src/system_variables.c
  engine/src/system_series.c
  engine/src/system_measure.c
  engine/src/system_omc.c
  engine/src/system_report.c
  engine/src/system_inputs.c
  engine/src/system_operation.c
  engine/src/system_cli.c
  engine/src/spice_model.c
  engine/src/spice_syntax.c
  engine/src/spice_expression.c
  engine/src/spice_element.c
  engine/src/spice_source.c
  engine/src/spice_names.c
  engine/src/spice_scope.c
  engine/src/spice_raw.c
  engine/src/spice_measure.c
  engine/src/spice_bench.c
  engine/src/spice_bench_check.c
  engine/src/spice_bind.c
  engine/src/spice_notes.c
  engine/src/spice_deck.c
  engine/src/simulate.c
  engine/src/simulate_run.c
  engine/src/simulate_cli.c
  engine/src/vary_math.c
  engine/src/vary_stats.c
  engine/src/vary_samples.c
  engine/src/vary_study.c
  engine/src/vary_check.c
  engine/src/vary_run.c
  engine/src/vary_judge.c
  engine/src/vary_notes.c
  engine/src/vary_report.c
  engine/src/vary_cli.c
  engine/src/drawings_shape.c
  engine/src/drawings_map.c
  engine/src/drawings_scan.c
  engine/src/drawings_contact.c
  engine/src/drawings_join.c
  engine/src/drawings_overlap.c
  engine/src/drawings_nets.c
  engine/src/drawings_index.c
  engine/src/drawings_facts.c
  engine/src/drawings_draw.c
  engine/src/drawings_report.c
  engine/src/drawings_html.c
  engine/src/drawings_tables.c
  engine/src/drawings_page.c
  engine/src/drawings_files.c
  engine/src/drawings_run.c
  engine/src/drawings_cli.c
  engine/src/sink.c
  engine/src/mcp_message.c
  engine/src/mcp_path.c
  engine/src/mcp_tools.c
  engine/src/mcp_run.c
  engine/src/mcp_result.c
  engine/src/mcp_server.c
  engine/src/mcp_cli.c
  engine/src/stock_time.c
  engine/src/stock_record.c
  engine/src/stock_live.c
  engine/src/stock_check.c
  engine/src/stock_report.c
  engine/src/stock_cli.c
  engine/src/reference_math.c
  engine/src/reference_json.c
  engine/src/reference_pattern.c
  engine/src/reference_design.c
  engine/src/reference_check.c
  engine/src/reference_binding.c
  engine/src/reference_run.c
  engine/src/reference_report.c
  engine/src/reference_circuit.c
  engine/src/reference_cli.c
  engine/src/part_import_input.c
  engine/src/part_import_convert.c
  engine/src/part_import_compare.c
  engine/src/part_import.c
  engine/src/part_import_report.c
  engine/src/part_import_cli.c
  engine/src/sha256.c
  engine/src/project_files.c
  engine/src/preview_binding.c
  engine/src/session.c
  engine/src/native_lookup.c
  engine/src/native_compare.c
  engine/src/native_preview.c
  engine/src/native_run.c
  engine/src/native_report.c
  engine/src/native_cli.c
  engine/src/preview_files.c
  engine/src/command_text.c
  engine/src/eval.c
  engine/src/eval_apply.c
  engine/src/eval_class.c
  engine/src/eval_cli.c
  engine/src/eval_compare.c
  engine/src/eval_edit.c
  engine/src/eval_explain.c
  engine/src/eval_finding.c
  engine/src/eval_homes.c
  engine/src/eval_merge.c
  engine/src/eval_next.c
  engine/src/eval_parts.c
  engine/src/eval_pins.c
  engine/src/eval_report.c
  engine/src/eval_scope.c
  engine/src/eval_state.c
  engine/src/tx_files.c
  engine/src/tx_journal.c
  engine/src/tx_run.c
  engine/src/project_tx.c
  engine/src/tx_cli.c
  engine/src/sheet_merge.c
  engine/src/sheet_merge_class.c
  engine/src/sheet_merge_hash.c
  engine/src/sheet_merge_item.c
  engine/src/sheet_merge_read.c
  engine/src/sheet_merge_write.c
  engine/src/upgrade_tools.c
  engine/src/upgrade.c
  engine/src/upgrade_record.c
  engine/src/upgrade_adopt.c
  engine/src/upgrade_report.c
  engine/src/upgrade_cli.c
  engine/src/upgrade_newer.c
  engine/src/decision_record.c
  engine/src/decision_log.c
  engine/src/review.c
  engine/src/review_input.c
  engine/src/review_check.c
  engine/src/review_rows.c
  engine/src/review_items.c
  engine/src/review_find.c
  engine/src/review_affected.c
  engine/src/review_report.c
  engine/src/review_decide.c
  engine/src/review_show.c
  engine/src/review_sign.c
  engine/src/review_cli.c
  engine/src/output_stage.c
  engine/src/table_write.c
  engine/src/bom.c
  engine/src/bom_cli.c
  engine/src/handoff.c
  engine/src/handoff_check.c
  engine/src/handoff_collect.c
  engine/src/handoff_list.c
  engine/src/handoff_names.c
  engine/src/handoff_page.c
  engine/src/handoff_report.c
  engine/src/handoff_cli.c
  engine/src/authority_ssh.c
  engine/src/platform/interrupt.c
  engine/src/platform/list_common.c)

add_library(copperline_core STATIC
  ${COPPERLINE_CORE_SOURCES}
  ${COPPERLINE_PLATFORM_SOURCE})
target_include_directories(copperline_core PUBLIC engine/include PRIVATE engine/src)
if(UNIX)
  target_link_libraries(copperline_core PUBLIC m)
endif()
if(WIN32)
  target_link_libraries(copperline_core PUBLIC ntdll advapi32)
  if(MSVC)
    target_compile_definitions(copperline_core PRIVATE COPPERLINE_COMPILER_MSVC=1)
  endif()
endif()
set_target_properties(copperline_core PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

add_executable(copperline engine/src/main.c)
target_link_libraries(copperline PRIVATE copperline_core)
set_target_properties(copperline PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

include(GNUInstallDirs)
include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineKiCad.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineProfile.cmake)
install(TARGETS copperline RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

set(COPPERLINE_KICAD_BUILDS_FILE
  "${CMAKE_CURRENT_LIST_DIR}/profiles/kicad-10-builds.json" CACHE FILEPATH
  "Path to the versioned tested KiCad build profile data")
get_filename_component(_cp_profile_data "${COPPERLINE_KICAD_BUILDS_FILE}"
  ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(COPPERLINE_KICAD_BUILDS_FILE "${_cp_profile_data}" CACHE FILEPATH
  "Path to the versioned tested KiCad build profile data" FORCE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${COPPERLINE_KICAD_BUILDS_FILE}")
set(COPPERLINE_GENERATED_PROFILE_HEADER
  "${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_build_profile.h")
copperline_load_build_profile("${COPPERLINE_KICAD_BUILDS_FILE}"
  COPPERLINE_TESTED_VERSION COPPERLINE_TESTED_BUILDS
  "${COPPERLINE_GENERATED_PROFILE_HEADER}")
target_include_directories(copperline_core PRIVATE
  "${CMAKE_CURRENT_BINARY_DIR}/generated")

set(COPPERLINE_REAL_KICAD_TESTS "AUTO" CACHE STRING
  "Run real KiCad 10.0.9 tests: AUTO, ON or OFF")
set_property(CACHE COPPERLINE_REAL_KICAD_TESTS PROPERTY STRINGS AUTO ON OFF)
set(COPPERLINE_KICAD_CLI "" CACHE FILEPATH "Trusted kicad-cli executable for real tests")
set(COPPERLINE_KICAD_EARLIER_CLI "" CACHE FILEPATH
  "Trusted kicad-cli of an older tested build for a real upgrade, if there is one")
set(COPPERLINE_KICAD_SHARE "" CACHE PATH "Trusted KiCad share/kicad library directory for real tests")

if(NOT COPPERLINE_REAL_KICAD_TESTS STREQUAL "AUTO"
   AND NOT COPPERLINE_REAL_KICAD_TESTS STREQUAL "ON"
   AND NOT COPPERLINE_REAL_KICAD_TESTS STREQUAL "OFF")
  message(FATAL_ERROR "COPPERLINE_REAL_KICAD_TESTS must be AUTO, ON or OFF.")
endif()

set(_cp_real_kicad OFF)
if(NOT COPPERLINE_REAL_KICAD_TESTS STREQUAL "OFF")
  set(_cp_cli "")
  set(_cp_problem "")
  if(COPPERLINE_KICAD_CLI)
    if(EXISTS "${COPPERLINE_KICAD_CLI}")
      set(_cp_cli "${COPPERLINE_KICAD_CLI}")
    else()
      set(_cp_problem "KiCad executable does not exist: ${COPPERLINE_KICAD_CLI}.")
    endif()
  elseif(WIN32)
    file(TO_CMAKE_PATH "$ENV{ProgramFiles}" _program_files)
    if(NOT _program_files)
      set(_program_files "C:/Program Files")
    endif()
    file(GLOB _kicad_candidates "${_program_files}/KiCad/*/bin/kicad-cli.exe")
    list(LENGTH _kicad_candidates _kicad_count)
    if(_kicad_count EQUAL 1)
      list(GET _kicad_candidates 0 _cp_cli)
    elseif(_kicad_count GREATER 1)
      set(_cp_problem "Multiple KiCad installations found.")
    else()
      set(_cp_problem "No KiCad ${COPPERLINE_TESTED_VERSION} installation found.")
    endif()
  else()
    find_program(_kicad_program kicad-cli
      PATHS /usr/bin /usr/local/bin /opt/kicad/bin
            /Applications/KiCad/KiCad.app/Contents/MacOS
      NO_DEFAULT_PATH)
    if(_kicad_program)
      set(_cp_cli "${_kicad_program}")
    else()
      set(_cp_problem "No KiCad ${COPPERLINE_TESTED_VERSION} installation found.")
    endif()
  endif()
  set(_cp_probe_ok FALSE)
  set(_cp_version "")
  set(_cp_commit "")
  if(_cp_cli)
    execute_process(COMMAND "${_cp_cli}" version --format plain
      RESULT_VARIABLE _kicad_probe
      OUTPUT_VARIABLE _cp_probe_version
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      TIMEOUT 10)
    set(_cp_version "${_cp_probe_version}")
    if(NOT "${_kicad_probe}" STREQUAL "0"
       OR NOT "${_cp_version}" STREQUAL "${COPPERLINE_TESTED_VERSION}")
      if(_cp_problem STREQUAL "")
        set(_cp_problem "Real tests require KiCad ${COPPERLINE_TESTED_VERSION}; found '${_cp_version}' at ${_cp_cli}.")
      endif()
    else()
      execute_process(COMMAND "${_cp_cli}" version --format commit
        RESULT_VARIABLE _kicad_commit_probe
        OUTPUT_VARIABLE _cp_probe_commit
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        TIMEOUT 10)
      string(TOLOWER "${_cp_probe_commit}" _cp_commit)
      list(FIND COPPERLINE_TESTED_BUILDS "${_cp_commit}" _cp_commit_index)
      if("${_kicad_commit_probe}" STREQUAL "0" AND NOT _cp_commit_index EQUAL -1)
        set(_cp_probe_ok TRUE)
      elseif(_cp_problem STREQUAL "")
        string(REPLACE ";" ", " _cp_tested_list "${COPPERLINE_TESTED_BUILDS}")
        set(_cp_problem "Real tests require a tested KiCad ${COPPERLINE_TESTED_VERSION} build (${_cp_tested_list}); found commit '${_cp_commit}' at ${_cp_cli}.")
      endif()
    endif()
  endif()
  if(_cp_probe_ok)
    if(NOT COPPERLINE_KICAD_SHARE)
      copperline_derive_share("${_cp_cli}" _share)
      set(COPPERLINE_KICAD_SHARE "${_share}")
    endif()
    set(COPPERLINE_KICAD_CLI "${_cp_cli}")
    file(TO_CMAKE_PATH "${COPPERLINE_KICAD_CLI}" COPPERLINE_KICAD_CLI)
    file(TO_CMAKE_PATH "${COPPERLINE_KICAD_SHARE}" COPPERLINE_KICAD_SHARE)
    set(COPPERLINE_KICAD_COMMIT "${_cp_commit}")
    set(_cp_real_kicad ON)
    message(STATUS "Using tested KiCad ${COPPERLINE_TESTED_VERSION} real tests: ${COPPERLINE_KICAD_CLI} (commit ${COPPERLINE_KICAD_COMMIT})")
  elseif(COPPERLINE_REAL_KICAD_TESTS STREQUAL "ON")
    if(_cp_problem STREQUAL "")
      set(_cp_problem "No KiCad ${COPPERLINE_TESTED_VERSION} installation found.")
    endif()
    message(FATAL_ERROR "${_cp_problem} Install KiCad ${COPPERLINE_TESTED_VERSION} or set -DCOPPERLINE_KICAD_CLI=... (or -DCOPPERLINE_REAL_KICAD_TESTS=OFF).")
  else()
    message(STATUS "KiCad ${COPPERLINE_TESTED_VERSION} real tests disabled (${_cp_problem}); running synthetic-only tests.")
  endif()
endif()

set(COPPERLINE_REAL_OMC_TESTS "AUTO" CACHE STRING
  "Run the tests with the installed OpenModelica: AUTO, ON or OFF")
set_property(CACHE COPPERLINE_REAL_OMC_TESTS PROPERTY STRINGS AUTO ON OFF)
if(NOT COPPERLINE_REAL_OMC_TESTS STREQUAL "AUTO"
   AND NOT COPPERLINE_REAL_OMC_TESTS STREQUAL "ON"
   AND NOT COPPERLINE_REAL_OMC_TESTS STREQUAL "OFF")
  message(FATAL_ERROR "COPPERLINE_REAL_OMC_TESTS must be AUTO, ON or OFF.")
endif()
set(COPPERLINE_OMC_CLI "" CACHE FILEPATH "Trusted omc executable for real tests")
set(_cp_real_omc OFF)
if(NOT COPPERLINE_REAL_OMC_TESTS STREQUAL "OFF")
  set(_cp_omc_problem "No OpenModelica found.")
  if(COPPERLINE_OMC_CLI)
    set(_cp_omc_problem "OpenModelica executable does not exist: ${COPPERLINE_OMC_CLI}.")
  else()
    find_program(_cp_omc_program omc
      PATHS /usr/bin /usr/local/bin /opt/openmodelica/bin NO_DEFAULT_PATH)
    if(_cp_omc_program)
      set(COPPERLINE_OMC_CLI "${_cp_omc_program}")
    endif()
  endif()
  if(COPPERLINE_OMC_CLI AND EXISTS "${COPPERLINE_OMC_CLI}")
    set(_cp_real_omc ON)
    message(STATUS "Using OpenModelica for real tests: ${COPPERLINE_OMC_CLI}")
  elseif(COPPERLINE_REAL_OMC_TESTS STREQUAL "ON")
    message(FATAL_ERROR "${_cp_omc_problem} Install omc or set -DCOPPERLINE_OMC_CLI=... (or -DCOPPERLINE_REAL_OMC_TESTS=OFF).")
  else()
    message(STATUS "OpenModelica real tests disabled (${_cp_omc_problem})")
  endif()
endif()

# The complete workflow of fixtures/panel needs more than one minute for each part
# and all real programs, so a normal run does not have it.
option(COPPERLINE_HANDOFF_TESTS
  "Run the complete schematic workflow with KiCad, ngspice and OpenModelica" OFF)

# The real simulator test needs the tested KiCad and ngspice 42: the levels of
# the models and the texts of the log are those of this version.
set(COPPERLINE_REAL_NGSPICE_TESTS "AUTO" CACHE STRING
  "Run real ngspice tests: AUTO, ON or OFF")
set_property(CACHE COPPERLINE_REAL_NGSPICE_TESTS PROPERTY STRINGS AUTO ON OFF)
set(COPPERLINE_NGSPICE_PROGRAM "" CACHE FILEPATH
  "Trusted ngspice executable for real tests")
if(NOT COPPERLINE_REAL_NGSPICE_TESTS MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "COPPERLINE_REAL_NGSPICE_TESTS must be AUTO, ON or OFF.")
endif()
set(_cp_real_ngspice OFF)
set(_cp_ngspice_tested 42)
if(NOT COPPERLINE_REAL_NGSPICE_TESTS STREQUAL "OFF")
  set(_cp_ngspice "${COPPERLINE_NGSPICE_PROGRAM}")
  if(NOT _cp_ngspice)
    find_program(_ngspice_program NAMES ngspice_con ngspice
      PATHS /usr/bin /usr/local/bin /opt/homebrew/bin NO_DEFAULT_PATH)
    if(_ngspice_program)
      set(_cp_ngspice "${_ngspice_program}")
    endif()
  endif()
  set(_cp_ngspice_text "")
  if(_cp_ngspice)
    execute_process(COMMAND "${_cp_ngspice}" --version
      RESULT_VARIABLE _ngspice_probe
      OUTPUT_VARIABLE _cp_ngspice_text ERROR_QUIET TIMEOUT 10)
  endif()
  set(_ngspice_found "no ngspice")
  if("${_cp_ngspice_text}" MATCHES "ngspice-([0-9][+.0-9]*)"
     AND "${_ngspice_probe}" STREQUAL "0")
    set(_ngspice_found "ngspice ${CMAKE_MATCH_1}")
  endif()
  if(_ngspice_found STREQUAL "ngspice ${_cp_ngspice_tested}" AND _cp_real_kicad)
    set(_cp_real_ngspice ON)
    message(STATUS "Using ${_ngspice_found} for real tests: ${_cp_ngspice}")
  else()
    set(_ngspice_need "They need ngspice ${_cp_ngspice_tested} and the tested KiCad. Found: ${_ngspice_found}.")
    if(COPPERLINE_REAL_NGSPICE_TESTS STREQUAL "ON")
      message(FATAL_ERROR "The real ngspice tests cannot run. ${_ngspice_need} Install both, or set -DCOPPERLINE_NGSPICE_PROGRAM=... (or -DCOPPERLINE_REAL_NGSPICE_TESTS=OFF).")
    endif()
    message(STATUS "The real ngspice tests are disabled. ${_ngspice_need}")
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  # Only the sources with a fault hook are compiled again. All other objects come
  # from the core library. The bundled verifier reads at most 512 compile entries.
  set(_cp_fault_sources "")
  # CopperlinePartsBuild.cmake uses this pattern for the sources of the parts.
  set(_cp_fault_hooks "COPPERLINE_TEST_FAULTS|CP_UPGRADE_STOP")
  # A search for the names in the text is much faster than a pattern for each line.
  function(copperline_has_fault_hook out_var source)
    set(${out_var} OFF PARENT_SCOPE)
    file(READ "${source}" text)
    string(REPLACE "|" ";" hooks "${_cp_fault_hooks}")
    foreach(hook IN LISTS hooks)
      string(FIND "${text}" "${hook}" position)
      if(NOT position EQUAL -1)
        set(${out_var} ON PARENT_SCOPE)
      endif()
    endforeach()
  endfunction()
  foreach(_cp_source IN LISTS COPPERLINE_CORE_SOURCES COPPERLINE_PLATFORM_SOURCE)
    copperline_has_fault_hook(_cp_fault_hook "${_cp_source}")
    if(_cp_fault_hook)
      list(APPEND _cp_fault_sources "${_cp_source}")
    endif()
  endforeach()
  # A new hook in a source starts a new configure, and the list stays correct.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${COPPERLINE_CORE_SOURCES} ${COPPERLINE_PLATFORM_SOURCE})
  add_executable(copperline-fault-cli engine/src/main.c ${_cp_fault_sources})
  target_link_libraries(copperline-fault-cli PRIVATE copperline_core)
  target_include_directories(copperline-fault-cli PRIVATE engine/include engine/src
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(copperline-fault-cli PRIVATE COPPERLINE_TEST_FAULTS=1)
  if(MSVC)
    target_compile_definitions(copperline-fault-cli PRIVATE COPPERLINE_COMPILER_MSVC=1)
  endif()
  # The core library and copperline have an entry for each of these sources in
  # the compile database already, and the verifier reads at most 512.
  set_target_properties(copperline-fault-cli PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)

  # The command with a profile of three invented builds, for the tests of an
  # upgrade between two stubs. The profile data of the product stays as it is.
  copperline_load_build_profile(
    "${CMAKE_CURRENT_LIST_DIR}/engine/tests/upgrade-builds.json"
    _cp_upgrade_version _cp_upgrade_builds
    "${CMAKE_CURRENT_BINARY_DIR}/generated-upgrade/copperline_build_profile.h")
  add_executable(copperline-upgrade-cli
    engine/src/main.c
    engine/src/kicad_adapter.c
    engine/src/tx_cli.c
    engine/src/tx_run.c
    engine/src/upgrade.c
    engine/src/upgrade_adopt.c)
  target_include_directories(copperline-upgrade-cli PRIVATE engine/include
    engine/src "${CMAKE_CURRENT_BINARY_DIR}/generated-upgrade")
  target_compile_definitions(copperline-upgrade-cli PRIVATE
    COPPERLINE_TEST_FAULTS=1)
  target_link_libraries(copperline-upgrade-cli PRIVATE copperline_core)
  # The core library and copperline have an entry for each of these sources in
  # the compile database already, and the verifier reads at most 512.
  set_target_properties(copperline-upgrade-cli PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)

  # The engine stops a stub at any time, also when the stub ends. A stub then
  # leaves a part of its coverage profile, and llvm-profdata refuses all profiles.
  # Thus a stub has no profile runtime. The measured programs keep it.
  function(copperline_stub_profile target)
    if(CMAKE_C_FLAGS MATCHES "-fprofile-instr-generate")
      target_link_options(${target} PRIVATE -noprofilelib)
    endif()
  endfunction()

  add_executable(copperline-kicad-stub engine/tests/stub_kicad.c)
  copperline_stub_profile(copperline-kicad-stub)
  target_link_libraries(copperline-kicad-stub PRIVATE copperline_core)
  if(WIN32)
    target_compile_definitions(copperline-kicad-stub PRIVATE COPPERLINE_TEST_WINDOWS=1)
  elseif(APPLE)
    target_compile_definitions(copperline-kicad-stub PRIVATE _DARWIN_C_SOURCE)
  else()
    target_compile_definitions(copperline-kicad-stub PRIVATE _XOPEN_SOURCE=700)
  endif()
  set_target_properties(copperline-kicad-stub PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-omc-stub engine/tests/stub_omc.c)
  copperline_stub_profile(copperline-omc-stub)
  target_link_libraries(copperline-omc-stub PRIVATE copperline_core)
  if(WIN32)
    target_compile_definitions(copperline-omc-stub PRIVATE COPPERLINE_TEST_WINDOWS=1)
  elseif(APPLE)
    target_compile_definitions(copperline-omc-stub PRIVATE _DARWIN_C_SOURCE)
  else()
    target_compile_definitions(copperline-omc-stub PRIVATE _XOPEN_SOURCE=700)
  endif()
  set_target_properties(copperline-omc-stub PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-ngspice-stub engine/tests/stub_ngspice.c)
  copperline_stub_profile(copperline-ngspice-stub)
  target_link_libraries(copperline-ngspice-stub PRIVATE copperline_core)
  set_target_properties(copperline-ngspice-stub PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  # The answers of this stub come from the values in its input.
  add_executable(copperline-divider-stub engine/tests/stub_divider.c)
  copperline_stub_profile(copperline-divider-stub)
  target_link_libraries(copperline-divider-stub PRIVATE copperline_core)
  set_target_properties(copperline-divider-stub PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-unit-tests engine/tests/test_text.c)
  target_link_libraries(copperline-unit-tests PRIVATE copperline_core)
  set_target_properties(copperline-unit-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-json-scan-tests engine/tests/test_json_scan.c)
  target_link_libraries(copperline-json-scan-tests PRIVATE copperline_core)
  set_target_properties(copperline-json-scan-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-circuit-json-tests engine/tests/test_circuit_json.c)
  target_link_libraries(copperline-circuit-json-tests PRIVATE copperline_core)
  set_target_properties(copperline-circuit-json-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-circuit-inspect-tests engine/tests/test_circuit_inspect.c)
  target_link_libraries(copperline-circuit-inspect-tests PRIVATE copperline_core)
  set_target_properties(copperline-circuit-inspect-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-fuzz-parser engine/tests/fuzz_parsers.c
    engine/tests/fuzz_system.c
    engine/tests/fuzz_stock.c
    engine/tests/fuzz_reference.c
    engine/tests/fuzz_simulate.c
    engine/tests/fuzz_vary.c)
  target_link_libraries(copperline-fuzz-parser PRIVATE copperline_core)
  target_include_directories(copperline-fuzz-parser PRIVATE engine/src)
  set_target_properties(copperline-fuzz-parser PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-test-engine-wrapper engine/tests/test_engine_wrapper.c)
  target_link_libraries(copperline-test-engine-wrapper PRIVATE copperline_core)
  target_include_directories(copperline-test-engine-wrapper PRIVATE engine/src)
  set_target_properties(copperline-test-engine-wrapper PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  set(_cp_engine_wrapper "$<TARGET_FILE:copperline-test-engine-wrapper>")

  if(WIN32)
    add_executable(copperline-win32-fault-tests
      engine/tests/test_win32_faults.c
      ${COPPERLINE_CIRCUIT_SOURCES}
      engine/src/platform/win32.c
      engine/src/platform/interrupt.c
      engine/src/platform/list_common.c
      engine/src/sink.c
      engine/src/text.c)
    target_include_directories(copperline-win32-fault-tests PRIVATE engine/src)
    target_link_libraries(copperline-win32-fault-tests PRIVATE ntdll advapi32)
    if(MSVC)
      target_compile_definitions(copperline-win32-fault-tests PRIVATE COPPERLINE_COMPILER_MSVC=1)
    endif()
    target_compile_definitions(copperline-win32-fault-tests PRIVATE
      COPPERLINE_TEST_WINDOWS=1 COPPERLINE_TEST_FAULTS=1)
    # The verifier reads at most 512 entries. See the POSIX test below.
    set_target_properties(copperline-win32-fault-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
      EXPORT_COMPILE_COMMANDS OFF)
  else()
    add_executable(copperline-posix-fault-tests
      engine/tests/test_posix_faults.c
      ${COPPERLINE_CIRCUIT_SOURCES}
      engine/src/platform/posix.c
      engine/src/platform/interrupt.c
      engine/src/platform/list_common.c
      engine/src/sink.c
      engine/src/text.c)
    target_include_directories(copperline-posix-fault-tests PRIVATE engine/src)
    target_compile_definitions(copperline-posix-fault-tests PRIVATE COPPERLINE_TEST_FAULTS=1)
    if(APPLE)
      target_compile_definitions(copperline-posix-fault-tests PRIVATE _DARWIN_C_SOURCE)
    else()
      target_compile_definitions(copperline-posix-fault-tests PRIVATE ${COPPERLINE_POSIX_DEFS})
    endif()
    # The core library has an entry for each engine source of this test in the
    # compile database already, and the verifier reads at most 512 entries. So
    # test_posix_faults.c has no entry either.
    set_target_properties(copperline-posix-fault-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
      EXPORT_COMPILE_COMMANDS OFF)
  endif()

  # Synthetic cases do not see a KiCad of the host. See test_helpers.cmake.
  # A sanitizer or coverage runtime does not permit an additional library, so
  # these builds test with the KiCad of the host visible.
  set(_cp_host_kicad_hider "")
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _cp_build_type)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux"
     AND NOT "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${_cp_build_type}}" MATCHES
       "-fsanitize|-fprofile|--coverage")
    add_library(copperline-hide-host-kicad MODULE engine/tests/hide_host_kicad.c)
    target_compile_definitions(copperline-hide-host-kicad PRIVATE
      _XOPEN_SOURCE=700)
    set_target_properties(copperline-hide-host-kicad PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    set(_cp_host_kicad_hider "$<TARGET_FILE:copperline-hide-host-kicad>")
    # A build of only the programs of one case gets this library too.
    add_dependencies(copperline-kicad-stub copperline-hide-host-kicad)
  endif()

  add_executable(copperline-discovery-probe engine/tests/discovery_probe.c)
  target_link_libraries(copperline-discovery-probe PRIVATE copperline_core)
  target_include_directories(copperline-discovery-probe PRIVATE engine/src)
  if(WIN32)
    target_compile_definitions(copperline-discovery-probe PRIVATE COPPERLINE_TEST_WINDOWS=1)
  endif()
  set_target_properties(copperline-discovery-probe PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  set(_cp_discovery_probe "$<TARGET_FILE:copperline-discovery-probe>")

  add_executable(copperline-requirements-tests engine/tests/test_requirements.c)
  target_link_libraries(copperline-requirements-tests PRIVATE copperline_core)
  set_target_properties(copperline-requirements-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-requirements-json-tests
    engine/tests/test_requirements_json.c)
  target_link_libraries(copperline-requirements-json-tests PRIVATE copperline_core)
  set_target_properties(copperline-requirements-json-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-requirements-operation-tests
    engine/tests/test_requirements_operation.c)
  target_link_libraries(copperline-requirements-operation-tests PRIVATE copperline_core)
  set_target_properties(copperline-requirements-operation-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-requirements-cli-tests
    engine/tests/test_requirements_cli.c)
  target_link_libraries(copperline-requirements-cli-tests PRIVATE copperline_core)
  set_target_properties(copperline-requirements-cli-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-part-record-tests
    engine/tests/test_part_record.c)
  target_link_libraries(copperline-part-record-tests PRIVATE copperline_core)
  set_target_properties(copperline-part-record-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-rail-tests engine/tests/test_rail.c)
  target_link_libraries(copperline-rail-tests PRIVATE copperline_core)
  set_target_properties(copperline-rail-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/rail-scratch/parts")

  add_executable(copperline-pcb-tests engine/tests/test_pcb.c)
  target_link_libraries(copperline-pcb-tests PRIVATE copperline_core)
  set_target_properties(copperline-pcb-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/pcb-scratch")
  add_executable(copperline-stress-tests engine/tests/test_stress.c)
  target_link_libraries(copperline-stress-tests PRIVATE copperline_core)
  set_target_properties(copperline-stress-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/stress-scratch/parts")

  add_executable(copperline-part-library-tests
    engine/tests/test_part_library.c)
  target_link_libraries(copperline-part-library-tests PRIVATE copperline_core)
  set_target_properties(copperline-part-library-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-stock-tests engine/tests/test_stock.c)
  target_link_libraries(copperline-stock-tests PRIVATE copperline_core)
  set_target_properties(copperline-stock-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-reference-tests engine/tests/test_reference.c)
  target_link_libraries(copperline-reference-tests PRIVATE copperline_core)
  set_target_properties(copperline-reference-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  add_executable(copperline-part-import-tests
    engine/tests/test_part_import.c)
  target_link_libraries(copperline-part-import-tests PRIVATE copperline_core)
  set_target_properties(copperline-part-import-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  add_test(NAME unit_part_import
    COMMAND $<TARGET_FILE:copperline-part-import-tests>)
  set_tests_properties(unit_part_import PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")

  add_library(copperline-schematic-harness OBJECT engine/tests/schem_harness.c
    engine/tests/index_rows.c)
  target_link_libraries(copperline-schematic-harness PRIVATE copperline_core)
  set_target_properties(copperline-schematic-harness PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  foreach(_schematic_test IN ITEMS schematic schematic-read schematic-random
      schematic-layout schematic-path
      schematic-overview schematic-index relayout)
    string(REPLACE "-" "_" _schematic_source "${_schematic_test}")
    add_executable(copperline-${_schematic_test}-tests
      engine/tests/test_${_schematic_source}.c)
    if(_schematic_test MATCHES "^schematic-(random|index)$")
      set(_cp_index_review "${CMAKE_CURRENT_BINARY_DIR}/unit-${_schematic_test}")
      file(MAKE_DIRECTORY "${_cp_index_review}")
      target_sources(copperline-${_schematic_test}-tests PRIVATE
        engine/tests/index_review.c)
      target_compile_definitions(copperline-${_schematic_test}-tests PRIVATE
        "INDEX_REVIEW_WORK=\"${_cp_index_review}\"")
    endif()
    target_link_libraries(copperline-${_schematic_test}-tests
      PRIVATE copperline-schematic-harness copperline_core)
    set_target_properties(copperline-${_schematic_test}-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endforeach()

  foreach(_cp_unit_test IN ITEMS mcp mcp_server kicad_readers
      snapshot_compare sheet_rules net_members net_property rule_inputs expectation preview project_tx sheet_merge
      eval upgrade decision review handoff authority
      sim_result spice_data spice_bench vary_math vary_study)
    string(REPLACE "_" "-" _cp_unit_target "copperline-${_cp_unit_test}-tests")
    add_executable(${_cp_unit_target} engine/tests/test_${_cp_unit_test}.c)
    target_link_libraries(${_cp_unit_target} PRIVATE copperline_core)
    set_target_properties(${_cp_unit_target} PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    add_test(NAME unit_${_cp_unit_test}
      COMMAND $<TARGET_FILE:${_cp_unit_target}>)
    set_tests_properties(unit_${_cp_unit_test} PROPERTIES
      TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
      LABELS "production;unit;mandatory")
  endforeach()
  # unit_review waits for the disk most of the time: the engine stores 1,300 small files, and
  # each one must be on the disk before it continues. A directory in memory has the same file
  # functions, and other programs cannot delay it.
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    execute_process(COMMAND test -d /dev/shm -a -w /dev/shm RESULT_VARIABLE _cp_no_memory)
    if(_cp_no_memory EQUAL 0)
      set_property(TEST unit_review PROPERTY ENVIRONMENT "TMPDIR=/dev/shm")
    endif()
  endif()

  add_executable(copperline-system-sim-tests
    engine/tests/test_system_sim.c engine/tests/test_system_scenario.c
    engine/tests/test_system_series.c)
  target_link_libraries(copperline-system-sim-tests PRIVATE copperline_core)
  set_target_properties(copperline-system-sim-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  add_test(NAME unit_system_sim
    COMMAND $<TARGET_FILE:copperline-system-sim-tests>)
  set_tests_properties(unit_system_sim PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_executable(copperline-system-omc-tests
    engine/tests/test_system_omc.c engine/tests/system_omc_cases.c)
  target_link_libraries(copperline-system-omc-tests PRIVATE copperline_core)
  set_target_properties(copperline-system-omc-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  add_test(NAME unit_system_omc
    COMMAND $<TARGET_FILE:copperline-system-omc-tests>
      $<TARGET_FILE:copperline-omc-stub>
      "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/system-simulation")
  set_tests_properties(unit_system_omc PROPERTIES
    TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  if(_cp_real_omc)
    add_executable(copperline-system-omc-real-tests
      engine/tests/test_system_omc_real.c engine/tests/system_omc_cases.c)
    target_link_libraries(copperline-system-omc-real-tests PRIVATE copperline_core)
    set_target_properties(copperline-system-omc-real-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    add_test(NAME real_openmodelica
      COMMAND $<TARGET_FILE:copperline-system-omc-real-tests>
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/system-simulation")
    set_tests_properties(real_openmodelica PROPERTIES
      TIMEOUT 600 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
      ENVIRONMENT "COPPERLINE_OMC=${COPPERLINE_OMC_CLI}"
      LABELS "openmodelica")
  endif()
  add_executable(copperline-system-report-tests
    engine/tests/test_system_report.c)
  target_link_libraries(copperline-system-report-tests PRIVATE copperline_core)
  set_target_properties(copperline-system-report-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  add_test(NAME unit_system_report
    COMMAND $<TARGET_FILE:copperline-system-report-tests>)
  set_tests_properties(unit_system_report PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")

  # The same source with the test faults: each interruption of a transaction.
  add_executable(copperline-tx-fault-tests
    engine/tests/test_project_tx.c
    ${_cp_fault_sources})
  target_include_directories(copperline-tx-fault-tests PRIVATE
    engine/include engine/src "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(copperline-tx-fault-tests
    PRIVATE COPPERLINE_TEST_FAULTS=1)
  # The test can leave out the flushes, which are 99% of its time on a busy disk.
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(copperline-tx-fault-tests PRIVATE fsync=cp_test_fsync)
  endif()
  target_link_libraries(copperline-tx-fault-tests PRIVATE copperline_core)
  if(MSVC)
    target_compile_definitions(copperline-tx-fault-tests PRIVATE COPPERLINE_COMPILER_MSVC=1)
  endif()
  set_target_properties(copperline-tx-fault-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)
  add_test(NAME unit_tx_faults
    COMMAND $<TARGET_FILE:copperline-tx-fault-tests>)
  set_tests_properties(unit_tx_faults PROPERTIES
    TIMEOUT 300 LABELS "production;unit;mandatory")

  # The same source with the test faults: each interruption of an added record.
  add_executable(copperline-decision-fault-tests
    engine/tests/test_decision.c
    engine/src/decision_record.c
    engine/src/decision_log.c
    engine/src/tx_run.c)
  target_include_directories(copperline-decision-fault-tests PRIVATE
    engine/include engine/src)
  target_compile_definitions(copperline-decision-fault-tests
    PRIVATE COPPERLINE_TEST_FAULTS=1)
  target_link_libraries(copperline-decision-fault-tests PRIVATE copperline_core)
  set_target_properties(copperline-decision-fault-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)
  add_test(NAME unit_decision_faults
    COMMAND $<TARGET_FILE:copperline-decision-fault-tests>)
  set_tests_properties(unit_decision_faults PROPERTIES
    TIMEOUT 120 LABELS "production;unit;mandatory")

  # The same source with another list of approvers and another ssh-keygen. Only
  # this program can select them.
  add_executable(copperline-authority-fault-tests
    engine/tests/test_authority.c
    engine/src/authority_ssh.c
    ${COPPERLINE_PLATFORM_SOURCE})
  target_include_directories(copperline-authority-fault-tests PRIVATE
    engine/include engine/src)
  target_compile_definitions(copperline-authority-fault-tests
    PRIVATE COPPERLINE_TEST_FAULTS=1)
  target_link_libraries(copperline-authority-fault-tests PRIVATE copperline_core)
  if(MSVC)
    target_compile_definitions(copperline-authority-fault-tests
      PRIVATE COPPERLINE_COMPILER_MSVC=1)
  endif()
  set_target_properties(copperline-authority-fault-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)
  add_test(NAME unit_authority_faults
    COMMAND $<TARGET_FILE:copperline-authority-fault-tests>)
  set_tests_properties(unit_authority_faults PROPERTIES
    TIMEOUT 300 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")

  # The warm session with a hook between the result and the last comparison.
  add_executable(copperline-bench-fixture engine/bench/fixture.c)
  set_target_properties(copperline-bench-fixture PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(UNIX)
    add_executable(copperline-session-bench engine/bench/session_bench.c)
    target_link_libraries(copperline-session-bench PRIVATE copperline_core)
    if(APPLE)
      target_compile_definitions(copperline-session-bench PRIVATE _DARWIN_C_SOURCE)
    else()
      target_compile_definitions(copperline-session-bench PRIVATE _XOPEN_SOURCE=700)
    endif()
    set_target_properties(copperline-session-bench PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endif()
  add_executable(copperline-session-tests
    engine/tests/test_session.c engine/src/session.c)
  target_include_directories(copperline-session-tests PRIVATE
    engine/include engine/src "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(copperline-session-tests
    PRIVATE COPPERLINE_TEST_FAULTS=1)
  target_link_libraries(copperline-session-tests PRIVATE copperline_core)
  if(WIN32)
    target_compile_definitions(copperline-session-tests PRIVATE COPPERLINE_TEST_WINDOWS=1)
  elseif(APPLE)
    target_compile_definitions(copperline-session-tests PRIVATE _DARWIN_C_SOURCE)
  else()
    target_compile_definitions(copperline-session-tests PRIVATE _XOPEN_SOURCE=700)
  endif()
  if(MSVC)
    target_compile_definitions(copperline-session-tests PRIVATE COPPERLINE_COMPILER_MSVC=1)
  endif()
  # The core library has an entry for session.c, and the verifier reads at most
  # 512. So this program has no entry in the compile database.
  set_target_properties(copperline-session-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    EXPORT_COMPILE_COMMANDS OFF)
  # This test writes its sheet files to a directory of its own.
  set(_cp_drawings_work "${CMAKE_CURRENT_BINARY_DIR}/unit-drawings")
  file(MAKE_DIRECTORY "${_cp_drawings_work}")
  add_executable(copperline-drawings-tests engine/tests/test_drawings.c)
  target_link_libraries(copperline-drawings-tests PRIVATE copperline_core)
  set_target_properties(copperline-drawings-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  add_test(NAME unit_drawings
    COMMAND $<TARGET_FILE:copperline-drawings-tests> "${_cp_drawings_work}")
  set_tests_properties(unit_drawings PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")

  add_test(NAME unit_path_join COMMAND $<TARGET_FILE:copperline-unit-tests>)
  set_tests_properties(unit_path_join PROPERTIES
    TIMEOUT 30 LABELS "production;unit;mandatory")
  add_test(NAME json_scan_unit
    COMMAND $<TARGET_FILE:copperline-json-scan-tests>)
  set_tests_properties(json_scan_unit PROPERTIES
    TIMEOUT 30 LABELS "production;unit;mandatory")
  add_test(NAME circuit_json_focused
    COMMAND $<TARGET_FILE:copperline-circuit-json-tests>
      "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/circuit-json")
  set_tests_properties(circuit_json_focused PROPERTIES
    TIMEOUT 120 LABELS "production;unit;mandatory")
  add_test(NAME circuit_json_inspect
    COMMAND $<TARGET_FILE:copperline-circuit-inspect-tests>
      "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/circuit-json")
  set_tests_properties(circuit_json_inspect PROPERTIES
    TIMEOUT 120 LABELS "production;unit;mandatory")
  if(WIN32)
    add_test(NAME unit_win32_faults
      COMMAND $<TARGET_FILE:copperline-win32-fault-tests>)
    # Its simulated virus scanner keeps files open for about 20 seconds.
    set_tests_properties(unit_win32_faults PROPERTIES
      TIMEOUT 90 LABELS "production;unit;mandatory")
  else()
    add_test(NAME unit_posix_faults
      COMMAND $<TARGET_FILE:copperline-posix-fault-tests>)
    set_tests_properties(unit_posix_faults PROPERTIES
      TIMEOUT 30 LABELS "production;unit;mandatory")
  endif()

  add_test(NAME unit_json_scan
    COMMAND $<TARGET_FILE:copperline-json-scan-tests>)
  set_tests_properties(unit_json_scan PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements
    COMMAND $<TARGET_FILE:copperline-requirements-tests>)
  set_tests_properties(unit_requirements PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements_json
    COMMAND $<TARGET_FILE:copperline-requirements-json-tests>)
  set_tests_properties(unit_requirements_json PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements_operation
    COMMAND $<TARGET_FILE:copperline-requirements-operation-tests>)
  set_tests_properties(unit_requirements_operation PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements_cli
    COMMAND $<TARGET_FILE:copperline-requirements-cli-tests>)
  set_tests_properties(unit_requirements_cli PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_part_record
    COMMAND $<TARGET_FILE:copperline-part-record-tests>)
  set_tests_properties(unit_part_record PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_rail
    COMMAND $<TARGET_FILE:copperline-rail-tests>
      "${CMAKE_BINARY_DIR}/rail-scratch")
  # The test evaluates each rule three times. It takes about 12 s, and about
  # 40 s with the address and undefined-behaviour sanitizers on one free core.
  # The limit leaves a margin for a slower or shared runner.
  set_tests_properties(unit_rail PROPERTIES
    TIMEOUT 240 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_pcb
    COMMAND $<TARGET_FILE:copperline-pcb-tests>
      "${CMAKE_BINARY_DIR}/pcb-scratch")
  set_tests_properties(unit_pcb PROPERTIES
    TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_stress
    COMMAND $<TARGET_FILE:copperline-stress-tests>
      "${CMAKE_BINARY_DIR}/stress-scratch")
  set_tests_properties(unit_stress PROPERTIES
    TIMEOUT 120 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_part_library
    COMMAND $<TARGET_FILE:copperline-part-library-tests>)
  set_tests_properties(unit_part_library PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_stock
    COMMAND $<TARGET_FILE:copperline-stock-tests>)
  set_tests_properties(unit_stock PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  add_test(NAME unit_reference
    COMMAND $<TARGET_FILE:copperline-reference-tests>)
  set_tests_properties(unit_reference PROPERTIES
    TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS "production;unit;mandatory")
  foreach(_schematic_test IN ITEMS schematic schematic-read schematic-random
      schematic-layout schematic-path
      schematic-overview schematic-index relayout)
    string(REPLACE "-" "_" _schematic_case "unit_${_schematic_test}")
    add_test(NAME ${_schematic_case}
      COMMAND $<TARGET_FILE:copperline-${_schematic_test}-tests>)
    set_tests_properties(${_schematic_case} PROPERTIES
      TIMEOUT 240 WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
      LABELS "production;unit;mandatory")
  endforeach()
  add_test(NAME unit_requirements_fixtures
    COMMAND ${CMAKE_COMMAND} -P
      "${CMAKE_SOURCE_DIR}/engine/tests/test_requirements_fixtures.cmake")
  set_tests_properties(unit_requirements_fixtures PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements_operation_fixtures
    COMMAND ${CMAKE_COMMAND}
      "-DOPERATION_EXE=$<TARGET_FILE:copperline-requirements-operation-tests>"
      "-DWORK_DIR=${CMAKE_BINARY_DIR}/test-work/unit_requirements_operation_fixtures"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/test_requirements_operation_fixtures.cmake")
  set_tests_properties(unit_requirements_operation_fixtures PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")

  include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineTestRoot.cmake)
  if(WIN32)
    set(_temp_base "$ENV{TEMP}")
    if(NOT _temp_base)
      set(_temp_base "$ENV{TMP}")
    endif()
  else()
    set(_temp_base "$ENV{TMPDIR}")
  endif()
  if(NOT _temp_base)
    set(_temp_base "/tmp")
  endif()
  file(TO_CMAKE_PATH "${_temp_base}" _temp_base)
  unset(COPPERLINE_TEST_ROOT)
  foreach(_try RANGE 1 4)
    string(RANDOM LENGTH 24 ALPHABET "0123456789abcdef" _rand)
    set(_candidate "${_temp_base}/copperline-test-${_rand}")
    if(NOT EXISTS "${_candidate}")
      copperline_test_root_guard(create "${_candidate}" "${CMAKE_BINARY_DIR}")
      set(COPPERLINE_TEST_ROOT "${_candidate}")
      break()
    endif()
  endforeach()
  if(NOT COPPERLINE_TEST_ROOT)
    message(FATAL_ERROR "Cannot create a private Copperline test directory.")
  endif()
  set(COPPERLINE_TEST_INSTALL "${COPPERLINE_TEST_ROOT}/install")
  # A short name, because a path on Windows has at most 259 characters.
  set(COPPERLINE_TEST_WORK "${COPPERLINE_TEST_ROOT}/w")
  set(COPPERLINE_INSTALLED_CLI
    "${COPPERLINE_TEST_INSTALL}/${CMAKE_INSTALL_BINDIR}/copperline${CMAKE_EXECUTABLE_SUFFIX}")
  # Add a test that is a CMake script. Only this function gives a directory for its
  # files, and it has the name of the test. So tests that run at the same time
  # cannot change the files of each other. The tests of engine/parts get theirs in
  # CopperlinePartsBuild.cmake. unit_test_parts checks both.
  function(copperline_add_case name)
    set(arguments "")
    math(EXPR last "${ARGC} - 1")
    foreach(index RANGE 1 ${last})
      string(REPLACE ";" "\\;" argument "${ARGV${index}}")
      list(APPEND arguments "${argument}")
    endforeach()
    add_test(NAME ${name}
      COMMAND ${CMAKE_COMMAND} "-DWORK=${COPPERLINE_TEST_WORK}/${name}" ${arguments})
  endfunction()

  file(WRITE "${CMAKE_BINARY_DIR}/copperline-test-root.txt"
    "${COPPERLINE_TEST_ROOT}\n${COPPERLINE_TEST_INSTALL}\n${COPPERLINE_INSTALLED_CLI}\n")

  add_test(NAME circuit_builder_contract
    COMMAND ${CMAKE_COMMAND}
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DWORK=${CMAKE_BINARY_DIR}/test-work/circuit_builder_contract"
      "-DCOMPILER=${CMAKE_C_COMPILER}"
      "-DCOMPILER_ID=${CMAKE_C_COMPILER_ID}"
      "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_builder_contract.cmake")
  set_tests_properties(circuit_builder_contract PROPERTIES
    TIMEOUT 120 LABELS "production;unit;mandatory")

  add_test(NAME production_install
    COMMAND ${CMAKE_COMMAND}
      "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DROOT=${COPPERLINE_TEST_ROOT}"
      "-DPREFIX=${COPPERLINE_TEST_INSTALL}"
      "-DWORK_DIR=${COPPERLINE_TEST_WORK}"
      "-DEXECUTABLE=${COPPERLINE_INSTALLED_CLI}"
      "-DCONFIG=$<CONFIG>"
      "-DBINDING=${CMAKE_BINARY_DIR}/test-evidence/installed-executable.sha256"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/install_fixture.cmake")
  set_tests_properties(production_install PROPERTIES
    FIXTURES_SETUP installed_cli TIMEOUT 60 LABELS "production;installed")

  add_test(NAME production_cleanup
    COMMAND ${CMAKE_COMMAND}
      "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DROOT=${COPPERLINE_TEST_ROOT}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/cleanup_fixture.cmake")
  set_tests_properties(production_cleanup PROPERTIES
    FIXTURES_CLEANUP installed_cli TIMEOUT 30 LABELS "production;installed")

  # The cases that build this project again use the core library of this build.
  set(_cp_outer_build "-DOUTER_BUILD=${CMAKE_BINARY_DIR}"
    "-DOUTER_CORE=$<TARGET_FILE:copperline_core>"
    "-DOUTER_COMPILER=${CMAKE_C_COMPILER}")
  foreach(_cmake_case IN ITEMS config multi roots programs)
    copperline_add_case(unit_cmake_${_cmake_case} ${_cp_outer_build}
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DMODULE=${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineKiCad.cmake"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_cmake_${_cmake_case}.cmake")
    set_tests_properties(unit_cmake_${_cmake_case} PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 360
      LABELS "production;installed;mandatory")
  endforeach()

  # A case that is registered here does not see a KiCad of the host. A case that
  # needs the real KiCad uses add_test and gets REAL_KICAD_CLI instead.
  # A stub with a sanitizer needs more address space than the engine gives to a
  # child, unless the engine also has the sanitizer. The candidate engine of the
  # qualification case is a separate build, so it gets the same flags.
  set(_cp_sanitizer_flags "")
  if("${CMAKE_C_FLAGS}" MATCHES "-fsanitize=")
    set(_cp_sanitizer_flags "${CMAKE_C_FLAGS}")
  endif()
  function(copperline_add_installed_case name script)
    copperline_add_case(${name} ${ARGN}
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DVERSION=${PROJECT_VERSION}"
        "-DSTUB_EXE=$<TARGET_FILE:copperline-kicad-stub>"
        "-DNGSPICE_STUB_EXE=$<TARGET_FILE:copperline-ngspice-stub>"
        "-DDIVIDER_STUB_EXE=$<TARGET_FILE:copperline-divider-stub>"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DDISCOVERY_PROBE=${_cp_discovery_probe}"
        "-DFAULT_CLI=$<TARGET_FILE:copperline-fault-cli>"
        "-DOMC_STUB_EXE=$<TARGET_FILE:copperline-omc-stub>"
        "-DREAL_OMC=${COPPERLINE_OMC_CLI}"
        "-DENGINE_WRAPPER=${_cp_engine_wrapper}"
        "-DHOST_KICAD_HIDER=${_cp_host_kicad_hider}"
        "-DSANITIZER_FLAGS=${_cp_sanitizer_flags}"
        "-DSANITIZER_COMPILER=${CMAKE_C_COMPILER}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/${script}")
    set_tests_properties(${name} PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 180
      LABELS "production;installed;mandatory")
  endfunction()

  copperline_add_installed_case(installed_inspect_synthetic case_inspect_synthetic.cmake)
  copperline_add_installed_case(installed_circuit_json case_circuit_json.cmake)
  copperline_add_installed_case(installed_tested_builds case_tested_builds.cmake)
  copperline_add_installed_case(installed_qualification case_qualification.cmake
    ${_cp_outer_build})
  set_tests_properties(installed_qualification PROPERTIES TIMEOUT 300)
  copperline_add_case(unit_profile_data
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DMODULE=${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineProfile.cmake"
      "-DDEFAULT_PROFILE=${COPPERLINE_KICAD_BUILDS_FILE}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_profile_data.cmake")
  set_tests_properties(unit_profile_data PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(unit_coverage_gate
      "-DGATE_SCRIPT=${CMAKE_CURRENT_LIST_DIR}/.github/checks/coverage-gate.cmake"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_coverage_gate.cmake")
  set_tests_properties(unit_coverage_gate PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(unit_junit_check
      "-DCHECK_SCRIPT=${CMAKE_CURRENT_LIST_DIR}/.github/checks/check-junit.cmake"
      "-DREQUIRED_CASES_FILE=${CMAKE_CURRENT_LIST_DIR}/engine/tests/required_cases.cmake"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_junit_check.cmake")
  set_tests_properties(unit_junit_check PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(unit_qualification_gate
      "-DGATE_SCRIPT=${CMAKE_CURRENT_LIST_DIR}/.github/checks/qualification-gate.cmake"
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_qualification_gate.cmake")
  set_tests_properties(unit_qualification_gate PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(unit_workflow_policy
      "-DPOLICY_SCRIPT=${CMAKE_CURRENT_LIST_DIR}/.github/checks/workflow-policy.cmake"
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_workflow_policy.cmake")
  set_tests_properties(unit_workflow_policy PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  include(engine/cmake/CopperlineTestParts.cmake)
  copperline_add_case(unit_test_parts
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
      "-DCONFIG=$<CONFIG>"
      "-DC_FLAGS=${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${_cp_build_type}}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_test_parts.cmake")
  set_tests_properties(unit_test_parts PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(unit_script_policy
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_script_policy.cmake")
  set_tests_properties(unit_script_policy PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 60
    LABELS "production;unit;mandatory")
  copperline_add_case(fuzz_replay
      "-DFUZZ_EXE=$<TARGET_FILE:copperline-fuzz-parser>"
      "-DCORPUS_DIR=${CMAKE_SOURCE_DIR}/engine/fuzz/corpus"
      "-DSYNTHETIC_SHARE=${CMAKE_SOURCE_DIR}/fixtures/synthetic-kicad/share/kicad"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_fuzz_replay.cmake")
  set_tests_properties(fuzz_replay PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 120
    LABELS "production;unit;mandatory")
  copperline_add_installed_case(installed_input_preservation case_input_preservation.cmake)
  copperline_add_installed_case(installed_s6_missing_cli case_s6_missing_cli.cmake)
  copperline_add_installed_case(installed_s6_unsupported_version case_s6_unsupported_version.cmake)
  copperline_add_installed_case(installed_s6_missing_symbols case_s6_missing_symbols.cmake)
  copperline_add_installed_case(installed_s6_missing_footprints case_s6_missing_footprints.cmake)
  copperline_add_installed_case(installed_s6_unreadable_libraries case_s6_unreadable_libraries.cmake)
  copperline_add_installed_case(installed_k1_recorded_selection case_k1_recorded_selection.cmake)
  copperline_add_installed_case(installed_k1_recorded_missing case_k1_recorded_missing.cmake)
  copperline_add_installed_case(installed_k1_ambiguous case_k1_ambiguous.cmake)
  copperline_add_installed_case(installed_invalid_input case_invalid_input.cmake)
  copperline_add_installed_case(installed_limits case_limits.cmake)
  # The PATH budget needs many starts of the programs. They are slow on Windows.
  set_tests_properties(installed_limits PROPERTIES TIMEOUT 300)
  copperline_add_installed_case(installed_image_size case_image_size.cmake)
  copperline_add_installed_case(installed_unsupported_format case_unsupported_format.cmake)
  copperline_add_installed_case(installed_timeout case_timeout.cmake)
  copperline_add_installed_case(installed_external_tool_failure case_external_tool_failure.cmake)
  copperline_add_installed_case(installed_subprocess_capture case_subprocess_capture.cmake)
  copperline_add_installed_case(installed_temp_confinement case_temp_confinement.cmake)
  copperline_add_installed_case(installed_settings case_settings.cmake)
  copperline_add_installed_case(installed_roundtrip_synthetic case_roundtrip_synthetic.cmake)
  copperline_add_installed_case(installed_roundtrip_upgrade_synthetic case_roundtrip_upgrade_synthetic.cmake)
  copperline_add_installed_case(installed_roundtrip_shared_sheets case_roundtrip_shared_sheets.cmake)
  copperline_add_installed_case(installed_unicode_texts case_unicode_texts.cmake)
  copperline_add_installed_case(installed_roundtrip_line_endings case_roundtrip_line_endings.cmake)
  copperline_add_installed_case(installed_roundtrip_integrity case_roundtrip_integrity.cmake)
  copperline_add_installed_case(installed_requirements_cli case_requirements_cli.cmake)
  copperline_add_installed_case(installed_part_evidence case_part_evidence.cmake)
  copperline_add_installed_case(installed_part_review case_part_review.cmake)
  copperline_add_installed_case(installed_reference case_reference.cmake)
  copperline_add_installed_case(installed_reference_parts case_reference_parts.cmake)
  copperline_add_installed_case(installed_reference_review case_reference_review.cmake)
  copperline_add_installed_case(installed_part_import case_part_import.cmake)
  copperline_add_installed_case(installed_schematic case_schematic.cmake)
  set_tests_properties(installed_roundtrip_synthetic PROPERTIES TIMEOUT 300)
  set_tests_properties(installed_schematic PROPERTIES TIMEOUT 600)
  copperline_add_installed_case(installed_schematic_review case_schematic_review.cmake)
  copperline_add_installed_case(installed_relayout case_relayout.cmake)
  copperline_add_installed_case(installed_rail_check case_rail_check.cmake)
  copperline_add_installed_case(installed_schematic_check case_schematic_check.cmake)
  copperline_add_installed_case(installed_tx case_tx.cmake)
  copperline_add_installed_case(installed_eval case_eval.cmake)
  copperline_add_installed_case(installed_eval_merge case_eval_merge.cmake)
  copperline_add_installed_case(installed_eval_parts case_eval_parts.cmake)
  copperline_add_installed_case(installed_eval_apply case_eval_apply.cmake)
  set_tests_properties(installed_schematic_check installed_eval
    installed_eval_merge installed_eval_parts installed_eval_apply PROPERTIES
    TIMEOUT 300)
  copperline_add_installed_case(installed_upgrade_check case_upgrade_check.cmake)
  copperline_add_case(installed_upgrade
      "-DCLI=${COPPERLINE_INSTALLED_CLI}"
      "-DUPGRADE_CLI=$<TARGET_FILE:copperline-upgrade-cli>"
      "-DSTUB_EXE=$<TARGET_FILE:copperline-kicad-stub>"
      "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
      "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
      "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
      "-DHOST_KICAD_HIDER=${_cp_host_kicad_hider}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_upgrade.cmake")
  set_tests_properties(installed_upgrade PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 300
    LABELS "production;installed;mandatory")
  copperline_add_installed_case(installed_review case_review.cmake)
  copperline_add_installed_case(installed_handoff case_handoff.cmake)
  copperline_add_installed_case(installed_native case_native.cmake)
  copperline_add_case(installed_session
      "-DCLI=${COPPERLINE_INSTALLED_CLI}"
      "-DSTUB_EXE=$<TARGET_FILE:copperline-kicad-stub>"
      "-DBENCH_FIXTURE=$<TARGET_FILE:copperline-bench-fixture>"
      "-DSESSION_TESTS=$<TARGET_FILE:copperline-session-tests>"
      "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
      "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
      "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_session.cmake")
  set_tests_properties(installed_session PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 300 COST 100
    LABELS "production;installed;mandatory")
  copperline_add_installed_case(installed_system_simulation case_system_simulation.cmake)
  # The case starts many programs, and a sanitizer makes each of them slower.
  set_tests_properties(installed_system_simulation PROPERTIES TIMEOUT 360)
  if(_cp_real_omc)
    copperline_add_installed_case(real_system_simulation case_system_simulation_real.cmake)
    set_tests_properties(real_system_simulation PROPERTIES
      TIMEOUT 900 LABELS "openmodelica")
    copperline_add_case(real_openmodelica_record
        "-DREAL_TESTS=$<TARGET_FILE:copperline-system-omc-real-tests>"
        "-DREAL_OMC=${COPPERLINE_OMC_CLI}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_system_record.cmake")
    set_tests_properties(real_openmodelica_record PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 400 LABELS "openmodelica")
  endif()
  copperline_add_installed_case(installed_constraints case_constraints.cmake)
  # The slowest hosted job, Windows Debug, needed 62 of the 180 seconds for the
  # circuit case with its repeats and 57 of 300 for the variation (run 51683569045).
  copperline_add_installed_case(installed_simulate_circuit case_simulate_circuit.cmake)
  copperline_add_installed_case(installed_simulate_variation case_simulate_variation.cmake)
  set_tests_properties(installed_simulate_circuit installed_simulate_variation
    PROPERTIES TIMEOUT 300)
  copperline_add_installed_case(installed_stress_check case_stress_check.cmake)
  copperline_add_installed_case(installed_drawings case_drawings.cmake)
  copperline_add_installed_case(installed_mcp case_mcp.cmake)
  copperline_add_installed_case(installed_mcp_session case_mcp_session.cmake)
  copperline_add_installed_case(installed_stock case_stock.cmake)
  if(NOT WIN32)
    copperline_add_installed_case(installed_posix_descriptors case_posix_descriptors.cmake)
  endif()

  if(_cp_real_kicad)
    copperline_add_case(installed_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        "-DREAL_JSON=${CMAKE_BINARY_DIR}/test-evidence/real-kicad-inspect.json"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_real_kicad.cmake")
    set_tests_properties(installed_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 180
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_roundtrip_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_roundtrip_real_kicad.cmake")
    set_tests_properties(installed_roundtrip_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 240
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_roundtrip_connectivity_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_roundtrip_connectivity_real_kicad.cmake")
    set_tests_properties(installed_roundtrip_connectivity_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_unicode_texts_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_unicode_texts_real_kicad.cmake")
    set_tests_properties(installed_unicode_texts_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_real_part_evidence
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        "-DSWEEP_EXE=$<TARGET_FILE:copperline-part-library-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_real_part_evidence.cmake")
    set_tests_properties(installed_real_part_evidence PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 600
      LABELS "production;installed;mandatory;real-kicad")
    foreach(_real_case IN ITEMS kicad local numbers detail overview check
        drawings)
      copperline_add_case(installed_schematic_real_${_real_case}
          "-DCLI=${COPPERLINE_INSTALLED_CLI}"
          "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
          "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
          "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
          "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
          "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
          "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
          "-DINDEX_EXE=$<TARGET_FILE:copperline-schematic-index-tests>"
          -P "${CMAKE_SOURCE_DIR}/engine/tests/case_schematic_real_${_real_case}.cmake")
      set_tests_properties(installed_schematic_real_${_real_case} PROPERTIES
        FIXTURES_REQUIRED installed_cli TIMEOUT 240
        LABELS "production;installed;mandatory;real-kicad")
    endforeach()
    copperline_add_case(installed_constraints_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_constraints_real_kicad.cmake")
    set_tests_properties(installed_constraints_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 240
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_relayout_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_relayout_real_kicad.cmake")
    set_tests_properties(installed_relayout_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300 COST 100
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_eval_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_eval_real_kicad.cmake")
    set_tests_properties(installed_eval_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300 COST 100
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_findings_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_findings_real_kicad.cmake")
    set_tests_properties(installed_findings_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300 COST 100
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_states_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        "-DPROPERTY_EXE=$<TARGET_FILE:copperline-net-property-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_states_real_kicad.cmake")
    set_tests_properties(installed_states_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300 COST 100
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_files_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_files_real_kicad.cmake")
    set_tests_properties(installed_files_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 240
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_upgrade_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DEARLIER_KICAD_CLI=${COPPERLINE_KICAD_EARLIER_CLI}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_upgrade_real_kicad.cmake")
    set_tests_properties(installed_upgrade_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 240
      LABELS "production;installed;mandatory;real-kicad")
    copperline_add_case(installed_native_real_kicad
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DNETS_EXE=$<TARGET_FILE:copperline-schematic-read-tests>"
        "-DBENCH_FIXTURE=$<TARGET_FILE:copperline-bench-fixture>"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_native_real_kicad.cmake")
    set_tests_properties(installed_native_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 240
      LABELS "production;installed;mandatory;real-kicad")
  endif()

  if(_cp_real_ngspice)
    copperline_add_case(installed_simulate_real
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_NGSPICE=${_cp_ngspice}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_simulate_real.cmake")
    set_tests_properties(installed_simulate_real PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300
      LABELS "production;installed;mandatory;real-kicad;real-ngspice")

    copperline_add_case(installed_variation_real
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_NGSPICE=${_cp_ngspice}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_variation_real.cmake")
    set_tests_properties(installed_variation_real PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 300
      LABELS "production;installed;mandatory;real-kicad;real-ngspice")
  endif()

  if(COPPERLINE_HANDOFF_TESTS)
    if(NOT _cp_real_kicad OR NOT _cp_real_ngspice OR NOT _cp_real_omc)
      message(FATAL_ERROR "COPPERLINE_HANDOFF_TESTS needs the tested KiCad, ngspice and OpenModelica.")
    endif()
    set(_handoff_parts complete blocked edited)
    if(COPPERLINE_KICAD_EARLIER_CLI)
      list(APPEND _handoff_parts upgrade)
    endif()
    foreach(_part IN LISTS _handoff_parts)
      copperline_add_case(real_handoff_${_part}
          "-DPART=${_part}"
          "-DKEEP=${CMAKE_BINARY_DIR}/test-evidence/handoff"
          "-DCLI=${COPPERLINE_INSTALLED_CLI}"
          "-DFAULT_CLI=$<TARGET_FILE:copperline-fault-cli>"
          "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
          "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
          "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
          "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
          "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
          "-DEARLIER_KICAD_CLI=${COPPERLINE_KICAD_EARLIER_CLI}"
          "-DREAL_NGSPICE=${_cp_ngspice}"
          "-DREAL_OMC=${COPPERLINE_OMC_CLI}"
          -P "${CMAKE_SOURCE_DIR}/engine/tests/case_handoff_real.cmake")
      set_tests_properties(real_handoff_${_part} PROPERTIES
        FIXTURES_REQUIRED installed_cli TIMEOUT 900 LABELS "handoff")
    endforeach()
  endif()

  # KiCad needs a processor and much memory bandwidth for the libraries. With four
  # such tests at a time, one command used its 30 seconds (run 51652703371). So
  # each of these tests uses the places of two. The cases of engine/parts do too.
  foreach(_real_case IN ITEMS schematic_real_kicad schematic_real_local
      schematic_real_numbers schematic_real_detail schematic_real_overview
      schematic_real_check schematic_real_drawings relayout_real_kicad
      eval_real_kicad findings_real_kicad states_real_kicad files_real_kicad
      native_real_kicad)
    if(TEST installed_${_real_case})
      set_tests_properties(installed_${_real_case} PROPERTIES PROCESSORS 2)
    endif()
  endforeach()

  # The long cases start first, so that no processor waits for one of them at
  # the end. This changes only the order.
  foreach(_long_case IN ITEMS installed_schematic_real_numbers
      unit_cmake_config unit_cmake_multi unit_cmake_roots
      installed_qualification installed_real_part_evidence
      installed_schematic_real_local installed_schematic_real_check
      installed_schematic_real_detail installed_relayout_real_kicad
      installed_roundtrip_connectivity_real_kicad installed_inspect_synthetic
      installed_schematic_real_kicad installed_part_evidence
      installed_schematic installed_mcp installed_schematic_review
      installed_simulate_variation
      installed_system_simulation)
    if(TEST ${_long_case})
      set_tests_properties(${_long_case} PROPERTIES COST 100)
    endif()
  endforeach()
endif()

# Board work registers its sources, tests and commands in engine/parts.
include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlinePartsBuild.cmake)

# All sources of the core library are known here.
include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineTestCore.cmake)
