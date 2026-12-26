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
file(REMOVE_RECURSE "${work}")
message(STATUS "PASS unit_cmake_programs")
