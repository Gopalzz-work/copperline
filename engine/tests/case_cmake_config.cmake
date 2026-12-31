# The library directory of KiCad, the default build type and the install directory.
cmake_policy(SET CMP0054 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/cmake_config_helpers.cmake" NO_POLICY_SCOPE)

function(cp_expect_share cli expected label)
  copperline_derive_share("${cli}" derived)
  if(NOT derived STREQUAL expected)
    message(FATAL_ERROR "${label}: expected '${expected}', got '${derived}'")
  endif()
endfunction()

function(cp_populate_share share)
  file(MAKE_DIRECTORY "${share}/template" "${share}/symbols"
    "${share}/footprints/Resistor_SMD.pretty")
  file(WRITE "${share}/template/sym-lib-table" "(sym_lib_table (version 7))\n")
  file(WRITE "${share}/symbols/Device.kicad_sym"
    "(kicad_symbol_lib (version 20251024) (symbol \"R\"))\n")
  file(WRITE "${share}/template/fp-lib-table" "(fp_lib_table (version 7))\n")
  file(WRITE "${share}/footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod"
    "(footprint \"R_0603_1608Metric\")\n")
endfunction()

function(cp_populate_tables_only share)
  file(MAKE_DIRECTORY "${share}/template")
  file(WRITE "${share}/template/sym-lib-table" "(sym_lib_table (version 7))\n")
  file(WRITE "${share}/template/fp-lib-table" "(fp_lib_table (version 7))\n")
endfunction()

file(MAKE_DIRECTORY
  "${work}/layout/absent/Contents/MacOS"
  "${work}/layout/empty-support/Contents/MacOS"
  "${work}/layout/empty-support/Contents/SharedSupport"
  "${work}/layout/empty-support/Contents/Resources/kicad"
  "${work}/layout/partial-support/Contents/MacOS"
  "${work}/layout/partial-support/Contents/SharedSupport"
  "${work}/layout/partial-support/Contents/Resources/kicad"
  "${work}/layout/populated-both/Contents/MacOS"
  "${work}/layout/populated-both/Contents/SharedSupport"
  "${work}/layout/populated-both/Contents/Resources/kicad"
  "${work}/layout/empty-both/Contents/MacOS"
  "${work}/layout/empty-both/Contents/SharedSupport"
  "${work}/layout/empty-both/Contents/Resources/kicad"
  "${work}/layout/resources-only/Contents/MacOS"
  "${work}/layout/resources-only/Contents/Resources/kicad"
  "${work}/layout/empty-resources-only/Contents/MacOS"
  "${work}/layout/empty-resources-only/Contents/Resources/kicad"
  "${work}/layout/binroot/bin"
  "${work}/layout/binroot/SharedSupport"
  "${work}/layout/custom/binaries")
cp_populate_share("${work}/layout/empty-support/Contents/Resources/kicad")
cp_populate_tables_only("${work}/layout/partial-support/Contents/SharedSupport")
cp_populate_share("${work}/layout/partial-support/Contents/Resources/kicad")
cp_populate_share("${work}/layout/populated-both/Contents/SharedSupport")
cp_populate_share("${work}/layout/populated-both/Contents/Resources/kicad")
cp_populate_share("${work}/layout/resources-only/Contents/Resources/kicad")
cp_populate_share("${work}/layout/binroot/SharedSupport")
cp_expect_share("${work}/layout/absent/Contents/MacOS/kicad-cli"
  "${work}/layout/absent/Contents/SharedSupport"
  "absent bundle share matches runtime default")
cp_expect_share("${work}/layout/empty-support/Contents/MacOS/kicad-cli"
  "${work}/layout/empty-support/Contents/Resources/kicad"
  "empty SharedSupport falls back to usable Resources/kicad")
cp_expect_share("${work}/layout/partial-support/Contents/MacOS/kicad-cli"
  "${work}/layout/partial-support/Contents/Resources/kicad"
  "SharedSupport without stock samples falls back")
cp_expect_share("${work}/layout/populated-both/Contents/MacOS/kicad-cli"
  "${work}/layout/populated-both/Contents/SharedSupport"
  "usable SharedSupport preference")
cp_expect_share("${work}/layout/empty-both/Contents/MacOS/kicad-cli"
  "${work}/layout/empty-both/Contents/SharedSupport"
  "empty bundle directories match runtime default")
cp_expect_share("${work}/layout/resources-only/Contents/MacOS/kicad-cli"
  "${work}/layout/resources-only/Contents/Resources/kicad"
  "usable Resources/kicad without SharedSupport")
cp_expect_share("${work}/layout/empty-resources-only/Contents/MacOS/kicad-cli"
  "${work}/layout/empty-resources-only/Contents/SharedSupport"
  "empty Resources/kicad and absent SharedSupport keep SharedSupport")
cp_expect_share("${work}/layout/binroot/bin/kicad-cli"
  "${work}/layout/binroot/share/kicad" "bin share derivation")
cp_expect_share("${work}/layout/custom/binaries/kicad-cli"
  "" "non-bin executable has no derived share")

if(UNIX AND NOT WIN32)
  set(link_probe "${work}/required-link-failure.cmake")
  file(WRITE "${link_probe}"
    "include(\"${SOURCE_DIR}/engine/tests/test_helpers.cmake\")\ncp_require_symlink(\"${work}/missing-target\" \"${work}/missing-parent/link\" \"required link proof\")\n")
  cp_run_expect_fail("required symlink helper must fail on unreachable link"
    "${CMAKE_COMMAND}" -P "${link_probe}")
  if(EXISTS "${work}/missing-parent/link")
    message(FATAL_ERROR "Failed required symlink created a link")
  endif()
endif()

set(sbin_build "${work}/sbin-build")
# This build states no type. c-cpp local also states none, and it stops the
# complete suite after 300 seconds, so the default must be an optimized build.
cp_run("${CMAKE_COMMAND};-E;env;--unset=CMAKE_BUILD_TYPE;${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${sbin_build};-G;Ninja;-DCOPPERLINE_REAL_KICAD_TESTS=OFF;-DCMAKE_INSTALL_BINDIR=sbin;${nested_options}")
file(STRINGS "${sbin_build}/CMakeCache.txt" build_type
  REGEX "^CMAKE_BUILD_TYPE:STRING=")
if(NOT "${build_type}" STREQUAL "CMAKE_BUILD_TYPE:STRING=Release")
  message(FATAL_ERROR "The default build type is not Release: ${build_type}")
endif()
cp_read_root("${sbin_build}" sbin_root)
if(NOT sbin_root_CLI MATCHES "/install/sbin/copperline")
  message(FATAL_ERROR "Installed CLI path does not use CMAKE_INSTALL_BINDIR: ${sbin_root_CLI}")
endif()
# The main suite runs each target and each case. This part needs only the
# command and one short installed case, two times in one build. CTest does not
# run a case if one of its programs is absent, so each program of the case is
# in this list.
execute_process(COMMAND "${CTEST_COMMAND}" --test-dir "${sbin_build}"
  -R "^installed_tested_builds$" -FA ".*" --show-only=json-v1
  OUTPUT_VARIABLE shown RESULT_VARIABLE shown_result)
if(NOT shown_result EQUAL 0)
  message(FATAL_ERROR "CTest does not show the short case: ${shown_result}")
endif()
# Only Linux builds without a sanitizer have the library that hides the KiCad of
# the host.
set(targets copperline copperline-kicad-stub copperline-ngspice-stub
  copperline-divider-stub
  copperline-omc-stub
  copperline-fault-cli
  copperline-discovery-probe copperline-test-engine-wrapper)
if(shown MATCHES "copperline-hide-host-kicad")
  list(APPEND targets copperline-hide-host-kicad)
endif()
cp_run("${CMAKE_COMMAND};--build;${sbin_build};--target;${targets}")
cp_expect_few_objects("${sbin_build}")
# An old CTest does not look for these programs, so this looks for each one.
string(JSON arguments LENGTH "${shown}" tests 0 command)
set(programs 0)
cp_build_forms("${sbin_build}" sbin_forms)
math(EXPR last "${arguments} - 1")
foreach(index RANGE ${last})
  string(JSON argument GET "${shown}" tests 0 command ${index})
  string(REGEX REPLACE "^-D[A-Z_]+=" "" argument "${argument}")
  cp_path_text(argument_text "${argument}")
  set(at -1)
  foreach(form IN LISTS sbin_forms)
    foreach(prefix IN ITEMS copperline- libcopperline-)
      string(FIND "${argument_text}" "${form}/${prefix}" place)
      if(place EQUAL 0)
        set(at 0)
      endif()
    endforeach()
  endforeach()
  if(at EQUAL 0)
    math(EXPR programs "${programs} + 1")
    if(NOT EXISTS "${argument}")
      message(FATAL_ERROR "The short case needs a program that is not built: ${argument}")
    endif()
  endif()
endforeach()
if(programs LESS 7)
  message(FATAL_ERROR "The short case names only ${programs} programs")
endif()
cp_run("${CTEST_COMMAND};--test-dir;${sbin_build};-R;^production_install$;--output-on-failure")
if(NOT EXISTS "${sbin_root_CLI}")
  message(FATAL_ERROR "Installed sbin executable not found: ${sbin_root_CLI}")
endif()
cp_run("${CTEST_COMMAND};--test-dir;${sbin_build};-R;^(production_install|installed_tested_builds|production_cleanup)$;--output-on-failure")
cp_run("${CTEST_COMMAND};--test-dir;${sbin_build};-R;^(production_install|installed_tested_builds|production_cleanup)$;--output-on-failure")
cp_remove_root("${sbin_root}")

file(REMOVE_RECURSE "${work}")
message(STATUS "PASS unit_cmake_config")
