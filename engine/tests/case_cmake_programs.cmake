# A wrong or an untested OpenModelica and ngspice.
cmake_policy(SET CMP0054 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/cmake_config_helpers.cmake" NO_POLICY_SCOPE)

# A wrong path of omc is named, and it never hides behind the search.
foreach(real IN ITEMS AUTO ON)
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}"
    -B "${work}/omc-${real}" -G Ninja -DCMAKE_BUILD_TYPE=Release
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF "-DCOPPERLINE_REAL_OMC_TESTS=${real}"
    "-DCOPPERLINE_OMC_CLI=${work}/no-omc"
    RESULT_VARIABLE omc_result OUTPUT_VARIABLE omc_out ERROR_VARIABLE omc_out)
  string(REGEX REPLACE "[ \n]+" " " omc_out "${omc_out}")
  cp_path_text(omc_text "${omc_out}")
  cp_build_forms("${work}/omc-${real}" build_forms)
  set(omc_named FALSE)
  foreach(form IN LISTS build_forms)
    string(REGEX REPLACE "/[^/]+$" "" form "${form}")
    string(FIND "${omc_text}" "does not exist: ${form}/no-omc." omc_place)
    if(NOT omc_place EQUAL -1)
      set(omc_named TRUE)
    endif()
  endforeach()
  if(NOT omc_named)
    message(FATAL_ERROR "omc ${real}: the wrong path is not named: ${omc_out}")
  endif()
  if((real STREQUAL "ON" AND omc_result EQUAL 0)
     OR (real STREQUAL "AUTO" AND NOT omc_result EQUAL 0))
    message(FATAL_ERROR "omc ${real}: configure gave ${omc_result}")
  endif()
endforeach()
cp_read_root("${work}/omc-AUTO" omc_root)
cp_remove_root("${omc_root}")

# The real simulator tests need ngspice 42. Another version stops ON, and AUTO
# leaves the tests out with a message.
if(UNIX)
  set(other_ngspice "${work}/ngspice-other")
  file(WRITE "${other_ngspice}"
    "#!/bin/sh\necho '** ngspice-43 : Circuit level simulation program'\n")
  file(CHMOD "${other_ngspice}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  foreach(mode IN ITEMS AUTO ON)
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}"
        -B "${work}/ngspice-${mode}" -G Ninja -DBUILD_TESTING=OFF
        -DCOPPERLINE_REAL_KICAD_TESTS=OFF
        "-DCOPPERLINE_REAL_NGSPICE_TESTS=${mode}"
        "-DCOPPERLINE_NGSPICE_PROGRAM=${other_ngspice}"
      RESULT_VARIABLE ngspice_result OUTPUT_VARIABLE ngspice_text
      ERROR_VARIABLE ngspice_error)
    string(REGEX REPLACE "[ \n]+" " " ngspice_text "${ngspice_text}${ngspice_error}")
    if(NOT ngspice_text MATCHES "They need ngspice 42 .*Found: ngspice 43\\.")
      message(FATAL_ERROR "${mode} does not name the version of ngspice: ${ngspice_text}")
    endif()
    if((mode STREQUAL "AUTO" AND NOT ngspice_result EQUAL 0)
       OR (mode STREQUAL "ON" AND ngspice_result EQUAL 0))
      message(FATAL_ERROR "${mode} with ngspice 43 has a wrong result: ${ngspice_result}")
    endif()
  endforeach()
endif()

# The other cases use the core library of their build. A library that is not the one that
# the new build would compile must stop the configuration, or a wrong list of sources
# passes. The first line is the control.
if(nested_core)
  set(facts_file "${OUTER_BUILD}/copperline-core-facts.txt")
  file(READ "${facts_file}" facts)
  string(REPLACE "engine/src/inspect.c;" "" fewer_sources "${facts}")
  string(REPLACE "COMPILE_OPTIONS=-Wall" "COMPILE_OPTIONS=-Wall;-DOTHER" other_options "${facts}")
  string(REPLACE "/copperline_parts_tools.h=" "/copperline_parts_tools.h=0" other_header "${facts}")
  foreach(kind IN ITEMS fewer_sources other_options other_header)
    if("${${kind}}" STREQUAL "${facts}")
      message(FATAL_ERROR "The facts of the core library have no text for ${kind}: ${facts}")
    endif()
    file(WRITE "${work}/${kind}.txt" "${${kind}}")
  endforeach()
  set(old_core "${work}/old-core.a")
  file(COPY_FILE "${OUTER_CORE}" "${old_core}")
  execute_process(COMMAND touch -t 200001010000 "${old_core}" COMMAND_ERROR_IS_FATAL ANY)
  foreach(proof IN ITEMS
      "${OUTER_CORE}|${facts_file}|The core library comes from another build"
      "${OUTER_CORE}|${work}/fewer_sources.txt|has other sources, options"
      "${OUTER_CORE}|${work}/other_options.txt|has other sources, options"
      "${OUTER_CORE}|${work}/other_header.txt|has other sources, options"
      "${old_core}|${facts_file}|is older than"
      "${work}/no-core.a|${facts_file}|do not exist")
    string(REPLACE "|" ";" proof "${proof}")
    list(GET proof 0 core)
    list(GET proof 1 core_facts)
    list(GET proof 2 expected)
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${work}/core"
        -G Ninja -DBUILD_TESTING=OFF -DCOPPERLINE_REAL_KICAD_TESTS=OFF ${nested_options}
        "-DCOPPERLINE_TEST_CORE=${core}" "-DCOPPERLINE_TEST_CORE_FACTS=${core_facts}"
      RESULT_VARIABLE core_result OUTPUT_VARIABLE core_text ERROR_VARIABLE core_error)
    string(REGEX REPLACE "[ \n]+" " " core_text "${core_text}${core_error}")
    if(NOT core_text MATCHES "${expected}"
       OR (core_result EQUAL 0 AND NOT expected MATCHES "^The core"))
      message(FATAL_ERROR "${expected}: configure gave ${core_result}: ${core_text}")
    endif()
  endforeach()
  # Two faults that are only in a build without tests: a definition of the directory and
  # other flags of one type. Neither of them is a property of the target.
  foreach(proof IN ITEMS "nothing|The core library comes from another build"
      "add_compile_definitions(COPPERLINE_OTHER=1)|has other sources, options"
      "set(CMAKE_C_FLAGS_RELEASE \"-O1\")|has other sources, options")
    string(REPLACE "|" ";" proof "${proof}")
    list(GET proof 0 fault)
    list(GET proof 1 expected)
    string(REGEX REPLACE "^nothing$" "" fault "${fault}")
    file(WRITE "${work}/fault.cmake" "if(NOT BUILD_TESTING)\n  ${fault}\nendif()\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${work}/core"
        -G Ninja -DBUILD_TESTING=OFF -DCOPPERLINE_REAL_KICAD_TESTS=OFF ${nested_options}
        "-DCMAKE_PROJECT_copperline_INCLUDE=${work}/fault.cmake"
      RESULT_VARIABLE core_result OUTPUT_VARIABLE core_text ERROR_VARIABLE core_error)
    string(REGEX REPLACE "[ \n]+" " " core_text "${core_text}${core_error}")
    if(NOT core_text MATCHES "${expected}"
       OR (core_result EQUAL 0 AND NOT expected MATCHES "^The core"))
      message(FATAL_ERROR "${fault}: configure gave ${core_result}: ${core_text}")
    endif()
  endforeach()
endif()

# A build with its own flags for one type, or with a compiler that has an argument, gives
# no core library to the cases. A second build with other settings could not link it.
if(NOT WIN32)
  foreach(proof IN ITEMS "-DCMAKE_BUILD_TYPE=Release|TRUE"
      "-DCMAKE_BUILD_TYPE=Release;-DCMAKE_C_FLAGS_RELEASE=-O1 -fwrapv|FALSE"
      "-DCMAKE_C_COMPILER=/usr/bin/env;-DCMAKE_C_COMPILER_ARG1=${OUTER_COMPILER}|FALSE")
    string(REGEX MATCH "^(.*)[|](.*)$" proof "${proof}")
    set(arguments "${CMAKE_MATCH_1}")
    set(expected "${CMAKE_MATCH_2}")
    file(REMOVE_RECURSE "${work}/flags")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=CFLAGS "${CMAKE_COMMAND}"
        -S "${SOURCE_DIR}" -B "${work}/flags" -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=OFF ${arguments}
      RESULT_VARIABLE flags_result OUTPUT_VARIABLE flags_text ERROR_VARIABLE flags_text)
    if(NOT flags_result EQUAL 0)
      message(FATAL_ERROR "${arguments}: configure gave ${flags_result}: ${flags_text}")
    endif()
    cp_read_root("${work}/flags" flags_root)
    cp_remove_root("${flags_root}")
    set(given FALSE)
    if(EXISTS "${work}/flags/copperline-core-facts.txt")
      set(given TRUE)
    endif()
    if(NOT given STREQUAL expected)
      message(FATAL_ERROR "${arguments}: the core library is given: ${given}")
    endif()
  endforeach()
endif()
file(REMOVE_RECURSE "${work}")
message(STATUS "PASS unit_cmake_programs")
