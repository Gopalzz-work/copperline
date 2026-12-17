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
    set_source_files_properties(${COPPERLINE_PLATFORM_SOURCE}
      PROPERTIES COMPILE_DEFINITIONS "_XOPEN_SOURCE=700")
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
  ${COPPERLINE_PLATFORM_SOURCE})
target_include_directories(copperline_core PUBLIC engine/include PRIVATE engine/src)
set_target_properties(copperline_core PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

add_executable(copperline engine/src/main.c)
target_link_libraries(copperline PRIVATE copperline_core)
set_target_properties(copperline PROPERTIES
  C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

include(GNUInstallDirs)
install(TARGETS copperline RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

option(COPPERLINE_REAL_KICAD_TESTS
  "Require a tested KiCad installation and run the real-library CTest cases" ON)
set(COPPERLINE_KICAD_CLI "" CACHE FILEPATH "Trusted kicad-cli executable for real tests")
set(COPPERLINE_KICAD_SHARE "" CACHE PATH "Trusted KiCad share/kicad library directory for real tests")

if(COPPERLINE_REAL_KICAD_TESTS)
  if(NOT COPPERLINE_KICAD_CLI)
    if(WIN32)
      file(TO_CMAKE_PATH "$ENV{ProgramFiles}" _program_files)
      if(NOT _program_files)
        set(_program_files "C:/Program Files")
      endif()
      file(GLOB _kicad_candidates "${_program_files}/KiCad/*/bin/kicad-cli.exe")
      list(LENGTH _kicad_candidates _kicad_count)
      if(_kicad_count EQUAL 1)
        list(GET _kicad_candidates 0 COPPERLINE_KICAD_CLI)
      elseif(_kicad_count GREATER 1)
        message(FATAL_ERROR "Multiple KiCad installations found. Set -DCOPPERLINE_KICAD_CLI=... to the tested build.")
      endif()
    else()
      find_program(_kicad_program kicad-cli
        PATHS /usr/bin /usr/local/bin /opt/kicad/bin
              /Applications/KiCad/KiCad.app/Contents/MacOS
        NO_DEFAULT_PATH)
      if(_kicad_program)
        set(COPPERLINE_KICAD_CLI "${_kicad_program}")
      endif()
    endif()
  endif()
  if(NOT COPPERLINE_KICAD_CLI OR NOT EXISTS "${COPPERLINE_KICAD_CLI}")
    message(FATAL_ERROR "Real KiCad tests require a tested kicad-cli executable. Install KiCad 10.0.8 or set -DCOPPERLINE_KICAD_CLI=... (or -DCOPPERLINE_REAL_KICAD_TESTS=OFF).")
  endif()
  if(NOT COPPERLINE_KICAD_SHARE)
    get_filename_component(_kicad_bin_dir "${COPPERLINE_KICAD_CLI}" DIRECTORY)
    get_filename_component(_kicad_root "${_kicad_bin_dir}" DIRECTORY)
    set(_share "${_kicad_root}/share/kicad")
    if(NOT EXISTS "${_share}")
      get_filename_component(_contents_dir "${_kicad_bin_dir}" DIRECTORY)
      if(EXISTS "${_contents_dir}/SharedSupport")
        set(_share "${_contents_dir}/SharedSupport")
      endif()
    endif()
    set(COPPERLINE_KICAD_SHARE "${_share}")
  endif()
  execute_process(COMMAND "${COPPERLINE_KICAD_CLI}" version --format plain
    RESULT_VARIABLE _kicad_probe
    OUTPUT_VARIABLE _kicad_version
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    TIMEOUT 10)
  if(NOT "${_kicad_probe}" STREQUAL "0" OR NOT "${_kicad_version}" STREQUAL "10.0.8")
    message(FATAL_ERROR "Real tests require KiCad 10.0.8; found '${_kicad_version}' at ${COPPERLINE_KICAD_CLI}. Set -DCOPPERLINE_KICAD_CLI=... or -DCOPPERLINE_REAL_KICAD_TESTS=OFF.")
  endif()
  file(TO_CMAKE_PATH "${COPPERLINE_KICAD_CLI}" COPPERLINE_KICAD_CLI)
  file(TO_CMAKE_PATH "${COPPERLINE_KICAD_SHARE}" COPPERLINE_KICAD_SHARE)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(copperline-kicad-stub engine/tests/stub_kicad.c)
  target_link_libraries(copperline-kicad-stub PRIVATE copperline_core)
  set_target_properties(copperline-kicad-stub PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

  if(WIN32)
    set(_temp_base "$ENV{TEMP}")
  else()
    set(_temp_base "$ENV{TMPDIR}")
  endif()
  if(NOT _temp_base)
    set(_temp_base "/tmp")
  endif()
  file(TO_CMAKE_PATH "${_temp_base}" _temp_base)
  string(SHA256 _build_hash "${CMAKE_BINARY_DIR}")
  string(SUBSTRING "${_build_hash}" 0 12 _build_tag)
  set(COPPERLINE_TEST_ROOT "${_temp_base}/copperline-test-${_build_tag}")
  set(COPPERLINE_TEST_INSTALL "${COPPERLINE_TEST_ROOT}/install")
  set(COPPERLINE_TEST_WORK "${COPPERLINE_TEST_ROOT}/work")
  set(COPPERLINE_INSTALLED_CLI
    "${COPPERLINE_TEST_INSTALL}/bin/copperline${CMAKE_EXECUTABLE_SUFFIX}")
  file(WRITE "${CMAKE_BINARY_DIR}/copperline-test-root.txt"
    "${COPPERLINE_TEST_ROOT}\n${COPPERLINE_TEST_INSTALL}\n${COPPERLINE_INSTALLED_CLI}\n")

  add_test(NAME production_install
    COMMAND ${CMAKE_COMMAND}
      "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DPREFIX=${COPPERLINE_TEST_INSTALL}"
      "-DWORK_DIR=${COPPERLINE_TEST_WORK}"
      "-DEXECUTABLE=${COPPERLINE_INSTALLED_CLI}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/install_fixture.cmake")
  set_tests_properties(production_install PROPERTIES
    FIXTURES_SETUP installed_cli TIMEOUT 60 LABELS "production;installed")

  add_test(NAME production_cleanup
    COMMAND ${CMAKE_COMMAND}
      "-DROOT=${COPPERLINE_TEST_ROOT}"
      -P "${CMAKE_SOURCE_DIR}/engine/tests/cleanup_fixture.cmake")
  set_tests_properties(production_cleanup PROPERTIES
    FIXTURES_CLEANUP installed_cli TIMEOUT 30 LABELS "production;installed")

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
        -P "${CMAKE_SOURCE_DIR}/engine/tests/${script}")
    set_tests_properties(${name} PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 60
      LABELS "production;installed;mandatory")
  endfunction()

  copperline_add_installed_case(installed_inspect_synthetic case_inspect_synthetic.cmake)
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

  if(COPPERLINE_REAL_KICAD_TESTS)
    add_test(NAME installed_real_kicad
      COMMAND ${CMAKE_COMMAND}
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DWORK=${COPPERLINE_TEST_WORK}"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_JSON=${CMAKE_BINARY_DIR}/test-evidence/real-kicad-inspect.json"
        -P "${CMAKE_SOURCE_DIR}/engine/tests/case_real_kicad.cmake")
    set_tests_properties(installed_real_kicad PROPERTIES
      FIXTURES_REQUIRED installed_cli TIMEOUT 60
      LABELS "production;installed;mandatory;real-kicad")
  endif()
endif()
