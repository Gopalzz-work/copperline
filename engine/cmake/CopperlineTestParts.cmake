# The three parts of the tests, for a command with a time limit. CMake calls this
# after it read the complete file, so the position of a new test is not
# important. A test needs only its label. With the label real-kicad, a name that
# begins with installed_schematic_ selects the part real-schematic.
function(copperline_write_test_parts)
  get_property(tests DIRECTORY PROPERTY TESTS)
  set(_cp_part_real_kicad "")
  set(_cp_part_real_schematic "")
  set(_cp_part_other "")
  foreach(name IN LISTS tests)
    get_property(is_setup TEST ${name} PROPERTY FIXTURES_SETUP)
    get_property(is_cleanup TEST ${name} PROPERTY FIXTURES_CLEANUP)
    get_property(labels TEST ${name} PROPERTY LABELS)
    if(is_setup OR is_cleanup)
      continue()
    endif()
    if("real-kicad" IN_LIST labels AND name MATCHES "^installed_schematic_")
      list(APPEND _cp_part_real_schematic ${name})
    elseif("real-kicad" IN_LIST labels)
      list(APPEND _cp_part_real_kicad ${name})
    else()
      list(APPEND _cp_part_other ${name})
    endif()
  endforeach()
  configure_file(engine/cmake/CTestCustom.cmake.in
    "${CMAKE_BINARY_DIR}/CTestCustom.cmake" @ONLY)
endfunction()
cmake_language(DEFER CALL copperline_write_test_parts)

# A sanitizer or coverage build runs some tests more slowly, and the disk of a
# hosted runner can be slow at the same time. So each test has three times its
# limit there, but at most 600 seconds if its own limit is not longer. CMake
# calls this after it read the complete file.
function(copperline_extend_test_limits)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" build_type)
  if(NOT "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${build_type}}" MATCHES
     "-fsanitize|-fprofile|--coverage")
    return()
  endif()
  get_property(tests DIRECTORY PROPERTY TESTS)
  foreach(name IN LISTS tests)
    get_property(limit TEST ${name} PROPERTY TIMEOUT)
    if(NOT "${limit}" MATCHES "^[0-9]+$" OR limit GREATER_EQUAL 600)
      continue()
    endif()
    math(EXPR limit "${limit} * 3")
    if(limit GREATER 600)
      set(limit 600)
    endif()
    set_property(TEST ${name} PROPERTY TIMEOUT ${limit})
  endforeach()
endfunction()
cmake_language(DEFER CALL copperline_extend_test_limits)
