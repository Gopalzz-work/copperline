cmake_minimum_required(VERSION 3.22)
project(copperline VERSION 0.1.0 LANGUAGES C)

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
  set(COPPERLINE_PLATFORM_SOURCE engine/src/platform/win32.c)
else()
  set(COPPERLINE_PLATFORM_SOURCE engine/src/platform/posix.c)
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

add_library(copperline_core STATIC
  engine/src/text.c
  engine/src/json_parse.c
  engine/src/sexpr.c
  engine/src/kicad_adapter.c
  engine/src/toolchain.c
  engine/src/inspect.c
  engine/src/report.c
  engine/src/json_scan.c
  engine/src/requirements.c
  engine/src/requirements_units.c
  engine/src/requirements_eval.c
  engine/src/requirements_trace.c
  engine/src/requirements_json.c
  engine/src/requirements_operation.c
  engine/src/requirements_report.c
  engine/src/requirements_cli.c
  engine/src/platform/list_common.c
  ${COPPERLINE_PLATFORM_SOURCE})
target_include_directories(copperline_core PUBLIC engine/include PRIVATE engine/src)
if(WIN32)
  target_link_libraries(copperline_core PUBLIC ntdll)
endif()
set_target_properties(copperline_core PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

add_executable(copperline engine/src/main.c)
target_link_libraries(copperline PRIVATE copperline_core)
set_target_properties(copperline PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

include(GNUInstallDirs)
include(${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineKiCad.cmake)
install(TARGETS copperline RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

set(COPPERLINE_REAL_KICAD_TESTS "AUTO" CACHE STRING
  "Run real KiCad 10.0.8 tests: AUTO, ON or OFF")
set_property(CACHE COPPERLINE_REAL_KICAD_TESTS PROPERTY STRINGS AUTO ON OFF)
set(COPPERLINE_KICAD_CLI "" CACHE FILEPATH "Trusted kicad-cli executable for real tests")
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
      set(_cp_problem "No KiCad 10.0.8 installation found.")
    endif()
  else()
    find_program(_kicad_program kicad-cli
      PATHS /usr/bin /usr/local/bin /opt/kicad/bin
            /Applications/KiCad/KiCad.app/Contents/MacOS
      NO_DEFAULT_PATH)
    if(_kicad_program)
      set(_cp_cli "${_kicad_program}")
    else()
      set(_cp_problem "No KiCad 10.0.8 installation found.")
    endif()
  endif()
  set(_cp_probe_ok FALSE)
  set(_cp_version "")
  set(_cp_commit "")
  # Keep this tested build list in sync with engine/src/kicad_adapter.c.
  set(_cp_tested_commits
    "e432beac2668303194ba2040274f9e5efe773fc0"
    "0000000000000000000000000000000000000000")
  if(_cp_cli)
    execute_process(COMMAND "${_cp_cli}" version --format plain
      RESULT_VARIABLE _kicad_probe
      OUTPUT_VARIABLE _cp_probe_version
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      TIMEOUT 10)
    set(_cp_version "${_cp_probe_version}")
    if(NOT "${_kicad_probe}" STREQUAL "0" OR NOT "${_cp_version}" STREQUAL "10.0.8")
      if(_cp_problem STREQUAL "")
        set(_cp_problem "Real tests require KiCad 10.0.8; found '${_cp_version}' at ${_cp_cli}.")
      endif()
    else()
      execute_process(COMMAND "${_cp_cli}" version --format commit
        RESULT_VARIABLE _kicad_commit_probe
        OUTPUT_VARIABLE _cp_probe_commit
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        TIMEOUT 10)
      string(TOLOWER "${_cp_probe_commit}" _cp_commit)
      if("${_kicad_commit_probe}" STREQUAL "0"
         AND "${_cp_commit}" IN_LIST _cp_tested_commits)
        set(_cp_probe_ok TRUE)
      elseif(_cp_problem STREQUAL "")
        set(_cp_problem "Real tests require a tested KiCad 10.0.8 build (commit e432beac2668303194ba2040274f9e5efe773fc0 or 0000000000000000000000000000000000000000); found commit '${_cp_commit}' at ${_cp_cli}.")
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
    message(STATUS "Using tested KiCad 10.0.8 real tests: ${COPPERLINE_KICAD_CLI} (commit ${COPPERLINE_KICAD_COMMIT})")
  elseif(COPPERLINE_REAL_KICAD_TESTS STREQUAL "ON")
    if(_cp_problem STREQUAL "")
      set(_cp_problem "No KiCad 10.0.8 installation found.")
    endif()
    message(FATAL_ERROR "${_cp_problem} Install KiCad 10.0.8 or set -DCOPPERLINE_KICAD_CLI=... (or -DCOPPERLINE_REAL_KICAD_TESTS=OFF).")
  else()
    message(STATUS "KiCad 10.0.8 real tests disabled (${_cp_problem}); running synthetic-only tests.")
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(copperline-kicad-stub engine/tests/stub_kicad.c)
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

  add_executable(copperline-unit-tests engine/tests/test_text.c)
  target_link_libraries(copperline-unit-tests PRIVATE copperline_core)
  set_target_properties(copperline-unit-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  if(WIN32)
    add_executable(copperline-win32-fault-tests
      engine/tests/test_win32_faults.c
      engine/src/platform/win32.c
      engine/src/platform/list_common.c
      engine/src/text.c)
    target_include_directories(copperline-win32-fault-tests PRIVATE engine/src)
    target_link_libraries(copperline-win32-fault-tests PRIVATE ntdll)
    target_compile_definitions(copperline-win32-fault-tests PRIVATE COPPERLINE_TEST_WINDOWS=1)
    set_target_properties(copperline-win32-fault-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  else()
    add_executable(copperline-posix-fault-tests
      engine/tests/test_posix_faults.c
      engine/src/platform/posix.c
      engine/src/platform/list_common.c
      engine/src/text.c)
    target_include_directories(copperline-posix-fault-tests PRIVATE engine/src)
    target_compile_definitions(copperline-posix-fault-tests PRIVATE COPPERLINE_TEST_FAULTS=1)
    if(APPLE)
      target_compile_definitions(copperline-posix-fault-tests PRIVATE _DARWIN_C_SOURCE)
    else()
      target_compile_definitions(copperline-posix-fault-tests PRIVATE ${COPPERLINE_POSIX_DEFS})
    endif()
    set_target_properties(copperline-posix-fault-tests PROPERTIES
      C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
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

  add_executable(copperline-json-scan-tests engine/tests/test_json_scan.c)
  target_link_libraries(copperline-json-scan-tests PRIVATE copperline_core)
  set_target_properties(copperline-json-scan-tests PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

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

  add_test(NAME unit_path_join COMMAND $<TARGET_FILE:copperline-unit-tests>)
  set_tests_properties(unit_path_join PROPERTIES
    TIMEOUT 30 LABELS "production;unit;mandatory")
  if(WIN32)
    add_test(NAME unit_win32_faults
      COMMAND $<TARGET_FILE:copperline-win32-fault-tests>)
    set_tests_properties(unit_win32_faults PROPERTIES
      TIMEOUT 30 LABELS "production;unit;mandatory")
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
  add_test(NAME unit_requirements_fixtures
    COMMAND ${CMAKE_COMMAND} -P
      "${CMAKE_SOURCE_DIR}/engine/tests/test_requirements_fixtures.cmake")
  set_tests_properties(unit_requirements_fixtures PROPERTIES
    TIMEOUT 60 LABELS "production;unit;mandatory")
  add_test(NAME unit_requirements_operation_fixtures
    COMMAND ${CMAKE_COMMAND}
      "-DOPERATION_EXE=$<TARGET_FILE:copperline-requirements-operation-tests>"
      "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/requirements-operation-fixtures"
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
  set(COPPERLINE_TEST_WORK "${COPPERLINE_TEST_ROOT}/work")
  set(COPPERLINE_INSTALLED_CLI
    "${COPPERLINE_TEST_INSTALL}/${CMAKE_INSTALL_BINDIR}/copperline${CMAKE_EXECUTABLE_SUFFIX}")
  file(WRITE "${CMAKE_BINARY_DIR}/copperline-test-root.txt"
    "${COPPERLINE_TEST_ROOT}\n${COPPERLINE_TEST_INSTALL}\n${COPPERLINE_INSTALLED_CLI}\n")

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

  add_test(NAME unit_cmake_config
    COMMAND ${CMAKE_COMMAND}
      "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
      "-DWORK=${COPPERLINE_TEST_WORK}"
      "-DMODULE=${CMAKE_CURRENT_LIST_DIR}/engine/cmake/CopperlineKiCad.cmake"
      "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
      "-DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/case_cmake_config.cmake")
  set_tests_properties(unit_cmake_config PROPERTIES
    FIXTURES_REQUIRED installed_cli TIMEOUT 180
    LABELS "production;installed;mandatory")

  function(copperline_add_installed_case name script)
    add_test(NAME ${name}
      COMMAND ${CMAKE_COMMAND}
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DSTUB_EXE=$<TARGET_FILE:copperline-kicad-stub>"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DWORK=${COPPERLINE_TEST_WORK}"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DDISCOVERY_PROBE=${_cp_discovery_probe}"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/${script}")
    set_tests_properties(${name} PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 180
      LABELS "production;installed;mandatory")
  endfunction()

  copperline_add_installed_case(installed_inspect_synthetic case_inspect_synthetic.cmake)
  copperline_add_installed_case(installed_tested_builds case_tested_builds.cmake)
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
  copperline_add_installed_case(installed_unsupported_format case_unsupported_format.cmake)
  copperline_add_installed_case(installed_timeout case_timeout.cmake)
  copperline_add_installed_case(installed_external_tool_failure case_external_tool_failure.cmake)
  copperline_add_installed_case(installed_subprocess_capture case_subprocess_capture.cmake)
  copperline_add_installed_case(installed_temp_confinement case_temp_confinement.cmake)
  copperline_add_installed_case(installed_settings case_settings.cmake)
  copperline_add_installed_case(installed_requirements_cli case_requirements_cli.cmake)
  if(NOT WIN32)
    copperline_add_installed_case(installed_posix_descriptors case_posix_descriptors.cmake)
  endif()

  if(_cp_real_kicad)
    add_test(NAME installed_real_kicad
      COMMAND ${CMAKE_COMMAND}
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DWORK=${COPPERLINE_TEST_WORK}"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        "-DREAL_JSON=${CMAKE_BINARY_DIR}/test-evidence/real-kicad-inspect.json"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_real_kicad.cmake")
    set_tests_properties(installed_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 180
      LABELS "production;installed;mandatory;real-kicad")
  endif()
endif()
