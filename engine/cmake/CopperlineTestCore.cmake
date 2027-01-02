# The cases of the build files configure and build this project again. The build that
# they are part of has compiled all sources of the engine. A second build of the same
# sources proves nothing about the build files, and its time increases with each new
# source. So these cases use the core library of their own build:
#   COPPERLINE_TEST_CORE        that library
#   COPPERLINE_TEST_CORE_FACTS  the sources, options and generated headers of it
# This file stops the configuration if one of these facts is different from what this
# build would compile. The sources that read the KiCad build profile are compiled again,
# because the profile is the input that a build can change (COPPERLINE_KICAD_BUILDS_FILE).
# A build for a person never sets these variables.
set(COPPERLINE_TEST_CORE "" CACHE FILEPATH "Only for tests: the core library of another build")
set(COPPERLINE_TEST_CORE_FACTS "" CACHE FILEPATH "Only for tests: the facts of that library")
set(_cp_profile_header "copperline_build_profile.h")

# All that decides the content of the core library, but not the type of the build. The
# definitions of the directory and the flags of each type get to the compiler too, but
# they are no properties of the target.
function(copperline_core_facts out_var)
  set(facts "")
  get_directory_property(value COMPILE_DEFINITIONS)
  string(APPEND facts "directory COMPILE_DEFINITIONS=${value}\n")
  foreach(flags IN ITEMS "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
    string(APPEND facts "CMAKE_C_FLAGS${flags}=${CMAKE_C_FLAGS${flags}}\n")
  endforeach()
  foreach(property IN ITEMS SOURCES COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FLAGS
      INCLUDE_DIRECTORIES LINK_LIBRARIES C_STANDARD C_EXTENSIONS)
    get_target_property(value copperline_core ${property})
    string(APPEND facts "${property}=${value}\n")
  endforeach()
  get_target_property(sources copperline_core SOURCES)
  foreach(source IN LISTS sources)
    foreach(property IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FLAGS)
      get_source_file_property(value "${source}" ${property})
      if(value)
        string(APPEND facts "${source} ${property}=${value}\n")
      endif()
    endforeach()
  endforeach()
  # The profile is compiled again, and only the fuzz program reads the list of its modes.
  file(GLOB headers "${CMAKE_CURRENT_BINARY_DIR}/generated/*.h")
  list(REMOVE_ITEM headers "${CMAKE_CURRENT_BINARY_DIR}/generated/${_cp_profile_header}"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_parts_fuzz.h")
  foreach(header IN LISTS headers)
    file(SHA256 "${header}" hash)
    string(APPEND facts "${header}=${hash}\n")
  endforeach()
  string(REPLACE "${CMAKE_CURRENT_BINARY_DIR}" "<build>" facts "${facts}")
  set(${out_var} "${facts}" PARENT_SCOPE)
endfunction()

set(_cp_core_facts "${CMAKE_CURRENT_BINARY_DIR}/copperline-core-facts.txt")
if(NOT COPPERLINE_TEST_CORE)
  # A library with a sanitizer or coverage needs the same options in the other build, and
  # MSVC cannot mix the C runtimes of Debug and Release. There, the cases compile all. The
  # same is true if the caller gives flags for one type, or a compiler with an argument.
  set(_cp_plain TRUE)
  foreach(_cp_type IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    string(STRIP "${CMAKE_C_FLAGS_${_cp_type}_INIT}" _cp_usual)
    string(STRIP "$CACHE{CMAKE_C_FLAGS_${_cp_type}}" _cp_cached)
    if(NOT _cp_cached STREQUAL _cp_usual)
      set(_cp_plain FALSE)
    endif()
  endforeach()
  if(BUILD_TESTING AND NOT MSVC AND _cp_plain AND "${CMAKE_C_FLAGS}" STREQUAL ""
     AND "${CMAKE_C_COMPILER_ARG1}" STREQUAL "")
    copperline_core_facts(_cp_facts)
    file(WRITE "${_cp_core_facts}" "${_cp_facts}")
  else()
    file(REMOVE "${_cp_core_facts}")
  endif()
  # With MSVC, each of these cases compiles the complete engine with all processors, but ctest
  # counts one. Beside two of them, installed_mcp needed 96 of its 180 seconds (run 53289671076).
  # So it never runs beside one of them, and they do not run beside each other.
  if(BUILD_TESTING AND MSVC)
    foreach(_build_case IN ITEMS unit_cmake_config unit_cmake_multi installed_qualification
        installed_parts_build installed_mcp)
      if(TEST ${_build_case})
        set_tests_properties(${_build_case} PROPERTIES RESOURCE_LOCK compiler)
      endif()
    endforeach()
  endif()
  return()
endif()

if(NOT EXISTS "${COPPERLINE_TEST_CORE}" OR NOT EXISTS "${COPPERLINE_TEST_CORE_FACTS}")
  message(FATAL_ERROR "COPPERLINE_TEST_CORE or its facts do not exist: ${COPPERLINE_TEST_CORE}")
endif()
copperline_core_facts(_cp_facts)
file(READ "${COPPERLINE_TEST_CORE_FACTS}" _cp_given)
if(NOT _cp_given STREQUAL _cp_facts)
  file(WRITE "${_cp_core_facts}" "${_cp_facts}")
  message(FATAL_ERROR "COPPERLINE_TEST_CORE has other sources, options or generated headers than this build. Compare ${COPPERLINE_TEST_CORE_FACTS} with ${_cp_core_facts}.")
endif()

get_target_property(_cp_sources copperline_core SOURCES)
set(_cp_profile_sources "")
foreach(_cp_source IN LISTS _cp_sources)
  get_filename_component(_cp_source "${_cp_source}" ABSOLUTE)
  if("${_cp_source}" IS_NEWER_THAN "${COPPERLINE_TEST_CORE}")
    message(FATAL_ERROR "COPPERLINE_TEST_CORE is older than ${_cp_source}. Build it first.")
  endif()
  file(READ "${_cp_source}" _cp_text)
  string(FIND "${_cp_text}" "${_cp_profile_header}" _cp_place)
  if(NOT _cp_place EQUAL -1)
    list(APPEND _cp_profile_sources "${_cp_source}")
  endif()
endforeach()
# A header that reads the profile hides its sources from the search above.
file(GLOB_RECURSE _cp_headers "${CMAKE_CURRENT_SOURCE_DIR}/engine/src/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/include/*.h")
foreach(_cp_header IN LISTS _cp_headers)
  file(READ "${_cp_header}" _cp_text)
  string(FIND "${_cp_text}" "${_cp_profile_header}" _cp_place)
  if(NOT _cp_place EQUAL -1)
    message(FATAL_ERROR "${_cp_header} reads ${_cp_profile_header}. Only a .c file can do this.")
  endif()
endforeach()
if(NOT _cp_profile_sources)
  message(FATAL_ERROR "No source of the core library reads ${_cp_profile_header}.")
endif()

# The program has these objects itself, so the linker never takes the old ones.
set_target_properties(copperline_core PROPERTIES SOURCES "${_cp_profile_sources}")
target_sources(copperline PRIVATE ${_cp_profile_sources})
# The other library needs the same system libraries, after it on the command line.
get_target_property(_cp_libraries copperline_core INTERFACE_LINK_LIBRARIES)
add_library(copperline_test_core STATIC IMPORTED)
set_target_properties(copperline_test_core PROPERTIES
  IMPORTED_LOCATION "${COPPERLINE_TEST_CORE}")
if(_cp_libraries)
  target_link_libraries(copperline_test_core INTERFACE ${_cp_libraries})
endif()
target_link_libraries(copperline_core PUBLIC copperline_test_core)
message(STATUS "The core library comes from another build: ${COPPERLINE_TEST_CORE}")
