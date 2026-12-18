include("${MODULE}")

set(work "${WORK}/cmake-config")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
find_program(NINJA_EXE ninja)
if(NOT NINJA_EXE)
  message(FATAL_ERROR "unit_cmake_config requires ninja")
endif()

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
  "Resources/kicad without SharedSupport")
cp_expect_share("${work}/layout/binroot/bin/kicad-cli"
  "${work}/layout/binroot/share/kicad" "bin share derivation")
cp_expect_share("${work}/layout/custom/binaries/kicad-cli"
  "" "non-bin executable has no derived share")

function(cp_run command)
  execute_process(COMMAND ${command}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Command failed (${result}): ${command}\n${output}\n${error}")
  endif()
endfunction()

function(cp_run_expect_fail label)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(result EQUAL 0)
    message(FATAL_ERROR "${label}: command unexpectedly succeeded\n${output}\n${error}")
  endif()
endfunction()

function(cp_read_root build_dir out_var)
  if(NOT EXISTS "${build_dir}/copperline-test-root.txt")
    message(FATAL_ERROR "Missing test root description in ${build_dir}")
  endif()
  file(STRINGS "${build_dir}/copperline-test-root.txt" lines)
  list(GET lines 0 root)
  list(GET lines 2 cli)
  set(${out_var} "${root}" PARENT_SCOPE)
  set(${out_var}_CLI "${cli}" PARENT_SCOPE)
endfunction()

function(cp_remove_root root)
  if(IS_DIRECTORY "${root}")
    if(EXISTS "${root}/.copperline-test-marker")
      file(REMOVE_RECURSE "${root}")
    else()
      message(FATAL_ERROR "Refusing to remove directory without marker: ${root}")
    endif()
  endif()
endfunction()

function(cp_hash path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "Missing executable: ${path}")
  endif()
  file(SHA256 "${path}" digest)
  set(${out_var} "${digest}" PARENT_SCOPE)
endfunction()

set(sbin_build "${work}/sbin-build")
cp_run("${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${sbin_build};-G;Ninja;-DCMAKE_BUILD_TYPE=Release;-DCOPPERLINE_REAL_KICAD_TESTS=OFF;-DCMAKE_INSTALL_BINDIR=sbin")
cp_read_root("${sbin_build}" sbin_root)
if(NOT sbin_root_CLI MATCHES "/install/sbin/copperline")
  message(FATAL_ERROR "Installed CLI path does not use CMAKE_INSTALL_BINDIR: ${sbin_root_CLI}")
endif()
cp_run("${CMAKE_COMMAND};--build;${sbin_build};--target;copperline")
cp_run("${CTEST_COMMAND};--test-dir;${sbin_build};-R;^production_install$;--output-on-failure")
if(NOT EXISTS "${sbin_root_CLI}")
  message(FATAL_ERROR "Installed sbin executable not found: ${sbin_root_CLI}")
endif()
cp_remove_root("${sbin_root}")

set(multi_build "${work}/multi-build")
cp_run("${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${multi_build};-G;Ninja Multi-Config;-DCOPPERLINE_REAL_KICAD_TESTS=OFF")
cp_read_root("${multi_build}" multi_root)
set(debug_exe "${multi_build}/Debug/copperline${EXE_SUFFIX}")
set(release_exe "${multi_build}/Release/copperline${EXE_SUFFIX}")
cp_run("${CMAKE_COMMAND};--build;${multi_build};--config;Debug;--target;copperline")
cp_hash("${debug_exe}" debug_hash)
cp_run("${CTEST_COMMAND};--test-dir;${multi_build};-C;Debug;-R;^production_install$;--output-on-failure")
cp_hash("${multi_root_CLI}" installed_hash)
if(NOT installed_hash STREQUAL debug_hash)
  message(FATAL_ERROR "Debug-only install did not select the Debug configuration")
endif()
cp_run("${CMAKE_COMMAND};--build;${multi_build};--config;Release;--target;copperline")
cp_hash("${release_exe}" release_hash)
if(debug_hash STREQUAL release_hash)
  message(FATAL_ERROR "Debug and Release binaries are identical")
endif()
cp_run("${CTEST_COMMAND};--test-dir;${multi_build};-C;Debug;-R;^production_install$;--output-on-failure")
cp_hash("${multi_root_CLI}" installed_debug_hash)
if(NOT installed_debug_hash STREQUAL debug_hash)
  message(FATAL_ERROR "Debug install selected the Release configuration")
endif()
cp_run("${CTEST_COMMAND};--test-dir;${multi_build};-C;Release;-R;^production_install$;--output-on-failure")
cp_hash("${multi_root_CLI}" installed_release_hash)
if(NOT installed_release_hash STREQUAL release_hash)
  message(FATAL_ERROR "Release install did not select the Release configuration")
endif()
cp_remove_root("${multi_root}")

# Install and cleanup fixtures must refuse unmarked or wrong-build roots.
set(refuse "${work}/fixture-refusal")
file(MAKE_DIRECTORY "${refuse}/unmarked" "${refuse}/wrong" "${refuse}/cleanup-unmarked"
  "${refuse}/cleanup-wrong" "${refuse}/cleanup-ok")
file(WRITE "${refuse}/unmarked/keep.txt" "keep\n")
file(WRITE "${refuse}/wrong/keep.txt" "keep\n")
file(WRITE "${refuse}/wrong/.copperline-test-marker" "${refuse}/other-build\n")
file(WRITE "${refuse}/cleanup-unmarked/keep.txt" "keep\n")
file(WRITE "${refuse}/cleanup-wrong/keep.txt" "keep\n")
file(WRITE "${refuse}/cleanup-wrong/.copperline-test-marker"
  "${refuse}/other-build\n")
file(WRITE "${refuse}/cleanup-ok/remove.txt" "remove\n")
file(WRITE "${refuse}/cleanup-ok/.copperline-test-marker"
  "${multi_build}\n")
set(fixture_install "${SOURCE_DIR}/engine/tests/install_fixture.cmake")
set(fixture_cleanup "${SOURCE_DIR}/engine/tests/cleanup_fixture.cmake")
foreach(root_name IN ITEMS unmarked wrong)
  cp_run_expect_fail("install fixture must refuse ${root_name} root"
    "${CMAKE_COMMAND}"
    "-DROOT=${refuse}/${root_name}"
    "-DBUILD_DIR=${multi_build}"
    "-DPREFIX=${refuse}/install"
    "-DWORK_DIR=${refuse}/install-work"
    "-DEXECUTABLE=${refuse}/install/copperline${EXE_SUFFIX}"
    "-DBINDING=${refuse}/binding.sha256"
    -P "${fixture_install}")
  if(NOT EXISTS "${refuse}/${root_name}/keep.txt")
    message(FATAL_ERROR "install fixture changed a refused ${root_name} root")
  endif()
endforeach()
foreach(root_name IN ITEMS cleanup-unmarked cleanup-wrong)
  cp_run_expect_fail("cleanup fixture must refuse ${root_name} root"
    "${CMAKE_COMMAND}"
    "-DROOT=${refuse}/${root_name}"
    "-DBUILD_DIR=${multi_build}"
    -P "${fixture_cleanup}")
  if(NOT EXISTS "${refuse}/${root_name}/keep.txt")
    message(FATAL_ERROR "cleanup fixture removed a refused ${root_name} root")
  endif()
endforeach()
cp_run("${CMAKE_COMMAND};-DROOT=${refuse}/cleanup-ok;-DBUILD_DIR=${multi_build};-P;${fixture_cleanup}")
if(EXISTS "${refuse}/cleanup-ok")
  message(FATAL_ERROR "cleanup fixture did not remove a matching marked root")
endif()
file(REMOVE_RECURSE "${work}")
message(STATUS "PASS unit_cmake_config")
