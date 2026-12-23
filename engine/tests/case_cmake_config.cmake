cmake_policy(SET CMP0054 NEW)
include("${MODULE}")
include("${SOURCE_DIR}/engine/cmake/CopperlineTestRoot.cmake")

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

# On Windows, the temporary directory can have a short name, such as RUNNER~1,
# and CMake can store the long name. Upper and lower case are the same there.
function(cp_path_text out_var text)
  string(REPLACE "\\" "/" text "${text}")
  if(WIN32)
    string(TOLOWER "${text}" text)
  endif()
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

# The two forms of the path of a build: that of this case and that of CMake.
function(cp_build_forms build out_var)
  file(STRINGS "${build}/CMakeCache.txt" stored
    REGEX "^CMAKE_CACHEFILE_DIR:INTERNAL=")
  string(REGEX REPLACE "^[^=]*=" "" stored "${stored}")
  if(stored STREQUAL "")
    message(FATAL_ERROR "The cache does not have its directory: ${build}")
  endif()
  cp_path_text(given "${build}")
  cp_path_text(stored "${stored}")
  set(${out_var} "${given}" "${stored}" PARENT_SCOPE)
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
cp_run("${CMAKE_COMMAND};-E;env;--unset=CMAKE_BUILD_TYPE;${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${sbin_build};-G;Ninja;-DCOPPERLINE_REAL_KICAD_TESTS=OFF;-DCMAKE_INSTALL_BINDIR=sbin")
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

# Install and cleanup fixtures must refuse unmarked, wrong-build or unsafe roots.
set(refuse "${work}/fixture-refusal")
file(MAKE_DIRECTORY "${refuse}")
foreach(root_name IN ITEMS unmarked wrong cleanup-unmarked cleanup-wrong
    cleanup-ok loose)
  copperline_test_root_guard(create "${refuse}/${root_name}" "${multi_build}")
endforeach()
file(REMOVE "${refuse}/unmarked/.copperline-test-marker")
file(WRITE "${refuse}/wrong/.copperline-test-marker" "${refuse}/other-build\n")
file(REMOVE "${refuse}/cleanup-unmarked/.copperline-test-marker")
file(WRITE "${refuse}/cleanup-wrong/.copperline-test-marker"
  "${refuse}/other-build\n")
foreach(root_name IN ITEMS unmarked wrong cleanup-unmarked cleanup-wrong loose)
  file(WRITE "${refuse}/${root_name}/keep.txt" "keep\n")
endforeach()
file(WRITE "${refuse}/cleanup-ok/remove.txt" "remove\n")
# Git leaves read-only files in a repository. The cleanup removes them, and it
# removes a link without a change to the target outside the root.
set(outside "${refuse}/outside")
foreach(file IN ITEMS "${refuse}/cleanup-ok/read-only.txt"
    "${refuse}/cleanup-ok/nested/deeper/read-only.txt"
    "${outside}/read-only.txt")
  file(WRITE "${file}" "read-only\n")
  if(WIN32)
    file(TO_NATIVE_PATH "${file}" native)
    execute_process(COMMAND "$ENV{SystemRoot}/System32/attrib.exe" +R
        "${native}" RESULT_VARIABLE read_only_result)
  else()
    execute_process(COMMAND chmod 400 "${file}"
      RESULT_VARIABLE read_only_result)
  endif()
  if(NOT read_only_result EQUAL 0)
    message(FATAL_ERROR "Cannot make a fixture file read-only: ${file}")
  endif()
endforeach()
if(WIN32)
  file(TO_NATIVE_PATH "${refuse}/cleanup-ok/nested/link" native_link)
  file(TO_NATIVE_PATH "${outside}" native_target)
  execute_process(COMMAND cmd /c mklink /J "${native_link}" "${native_target}"
    RESULT_VARIABLE link_result OUTPUT_QUIET)
else()
  file(CREATE_LINK "${outside}" "${refuse}/cleanup-ok/nested/link"
    RESULT link_result SYMBOLIC)
endif()
if(NOT link_result STREQUAL "0")
  message(FATAL_ERROR "Cannot make a link in the fixture root: ${link_result}")
endif()
if(WIN32)
  set(icacls_exe "$ENV{SystemRoot}/System32/icacls.exe")
  execute_process(COMMAND "${icacls_exe}" "${refuse}/loose" /grant
      "*S-1-1-0:(OI)(CI)M"
    RESULT_VARIABLE loose_acl_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT loose_acl_result EQUAL 0)
    message(FATAL_ERROR "Cannot make loose fixture root writable by another principal")
  endif()
else()
  file(CHMOD "${refuse}/loose" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_WRITE GROUP_EXECUTE
    WORLD_READ WORLD_WRITE WORLD_EXECUTE)
endif()
set(fixture_install "${SOURCE_DIR}/engine/tests/install_fixture.cmake")
set(fixture_cleanup "${SOURCE_DIR}/engine/tests/cleanup_fixture.cmake")
foreach(root_name IN ITEMS unmarked wrong loose)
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
foreach(root_name IN ITEMS cleanup-unmarked cleanup-wrong loose)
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
if(NOT EXISTS "${outside}/read-only.txt")
  message(FATAL_ERROR "cleanup fixture removed the target of a link")
endif()
if(WIN32)
  file(TO_NATIVE_PATH "${outside}/read-only.txt" native)
  set(attrib_exe "$ENV{SystemRoot}/System32/attrib.exe")
  execute_process(COMMAND "${attrib_exe}" "${native}"
    OUTPUT_VARIABLE outside_attributes)
  if(NOT outside_attributes MATCHES "^[A-Z ]*R[A-Z ]* [A-Z]:")
    message(FATAL_ERROR
      "cleanup fixture changed the target of a link: ${outside_attributes}")
  endif()
  execute_process(COMMAND "${attrib_exe}" -R "${native}")
endif()

# A cleanup that cannot remove all files must report a failure. On Windows an
# open file stops the deletion. On POSIX a directory without write permission
# stops it, but not for root. An rm that fails covers the report for each user.
set(stuck "${refuse}/cleanup-stuck")
copperline_test_root_guard(create "${stuck}" "${multi_build}")
file(MAKE_DIRECTORY "${stuck}/nested")
file(WRITE "${stuck}/nested/keep.txt" "keep\n")
function(cp_expect_cleanup_failure label cause)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(result EQUAL 0)
    message(FATAL_ERROR "${label}: the cleanup reported success: ${output}")
  endif()
  if(NOT EXISTS "${stuck}/nested/keep.txt")
    message(FATAL_ERROR "${label}: the file was removed, so this proves nothing")
  endif()
  # CMake and PowerShell divide long lines.
  string(REGEX REPLACE "[ \r\n]+" " " text "${output}${error}")
  if(NOT text MATCHES "Test root guard remove failed"
     OR NOT text MATCHES "${cause}")
    message(FATAL_ERROR "${label}: another failure: ${output}${error}")
  endif()
endfunction()
set(stuck_cleanup "${CMAKE_COMMAND}" "-DROOT=${stuck}"
  "-DBUILD_DIR=${multi_build}" -P "${fixture_cleanup}")
if(WIN32)
  file(WRITE "${refuse}/hold.ps1" "
$held = [System.IO.File]::Open('${stuck}/nested/keep.txt', 'Open', 'Read', 'None')
& '${CMAKE_COMMAND}' '-DROOT=${stuck}' '-DBUILD_DIR=${multi_build}' -P '${fixture_cleanup}'
$code = $LASTEXITCODE
$held.Close()
exit $code
")
  cp_expect_cleanup_failure("cleanup with an open file" "keep.txt"
    powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass
    -File "${refuse}/hold.ps1")
  # The failed cleanup can have removed the marker, so the guard refuses the
  # rest of the root.
  file(REMOVE_RECURSE "${stuck}")
else()
  set(failing_bin "${refuse}/failing-bin")
  file(WRITE "${failing_bin}/rm"
    "#!/bin/sh\necho 'rm: test failure' >&2\nexit 1\n")
  file(CHMOD "${failing_bin}/rm" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  cp_expect_cleanup_failure("cleanup with a failing rm" "rm: test failure"
    "${CMAKE_COMMAND}" -E env "PATH=${failing_bin}:$ENV{PATH}"
    ${stuck_cleanup})
  execute_process(COMMAND id -u OUTPUT_VARIABLE user_id
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(user_id STREQUAL "0")
    message(STATUS "SKIP cleanup of a locked directory as root; hosted non-root jobs cover it")
    copperline_test_root_guard(remove "${stuck}" "${multi_build}")
    if(EXISTS "${stuck}")
      message(FATAL_ERROR "The control cleanup did not remove the root")
    endif()
  else()
    file(CHMOD "${stuck}/nested" PERMISSIONS OWNER_READ OWNER_EXECUTE)
    cp_expect_cleanup_failure("cleanup of a locked directory" "nested"
      ${stuck_cleanup})
    file(CHMOD "${stuck}/nested" PERMISSIONS
      OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    file(REMOVE_RECURSE "${stuck}")
  endif()
endif()

if(WIN32)
  set(icacls_exe "$ENV{SystemRoot}/System32/icacls.exe")
  set(guard_probe "${work}/guard-probe")
  copperline_test_root_guard(create "${guard_probe}" "${multi_build}")
  execute_process(COMMAND powershell.exe -NoProfile -NonInteractive
      -ExecutionPolicy Bypass
      -File "${SOURCE_DIR}/engine/tests/fixture_guard_check.ps1"
      -Root "${guard_probe}" -BuildDir "${multi_build}"
    RESULT_VARIABLE guard_check_result OUTPUT_VARIABLE guard_check_out
    ERROR_VARIABLE guard_check_err)
  if(NOT guard_check_result EQUAL 0)
    message(FATAL_ERROR "Guard probe check failed: ${guard_check_out} ${guard_check_err}")
  endif()
  set(guard_marker "${guard_probe}/.copperline-test-marker")
  execute_process(COMMAND "${icacls_exe}" "${guard_marker}"
      /grant "*S-1-1-0:M"
    RESULT_VARIABLE marker_grant_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT marker_grant_result EQUAL 0)
    message(FATAL_ERROR "Cannot make marker writable by another principal")
  endif()
  cp_run_expect_fail("guard must refuse marker writable by another principal"
    powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass
    -File "${SOURCE_DIR}/engine/cmake/fixture_guard.ps1"
    -Action validate -Path "${guard_probe}" -BuildDir "${multi_build}")
  execute_process(COMMAND "${icacls_exe}" "${guard_marker}"
      /remove:g "*S-1-1-0"
    RESULT_VARIABLE marker_restore_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT marker_restore_result EQUAL 0)
    message(FATAL_ERROR "Cannot restore marker permissions")
  endif()
  copperline_test_root_guard(validate "${guard_probe}" "${multi_build}")
  copperline_test_root_guard(remove "${guard_probe}" "${multi_build}")
endif()

# Unsafe shared temporary parents must be refused without creating a root.
set(shared_parent "${work}/shared-parent")
file(MAKE_DIRECTORY "${shared_parent}")
if(WIN32)
  execute_process(COMMAND "${icacls_exe}" "${shared_parent}" /grant
      "*S-1-1-0:(OI)(CI)M"
    RESULT_VARIABLE shared_acl_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT shared_acl_result EQUAL 0)
    message(FATAL_ERROR "Cannot make shared test parent writable by another principal")
  endif()
  cp_run_expect_fail("configure must refuse unsafe shared TEMP"
    "${CMAKE_COMMAND}" -E env
    "TEMP=${shared_parent}" "TMP=${shared_parent}"
    "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${work}/shared-build"
    -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOPPERLINE_REAL_KICAD_TESTS=OFF)
  execute_process(COMMAND "${icacls_exe}" "${shared_parent}" /remove:g
      "*S-1-1-0"
    RESULT_VARIABLE shared_restore_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT shared_restore_result EQUAL 0)
    message(FATAL_ERROR "Cannot restore shared test parent permissions")
  endif()
else()
  file(CHMOD "${shared_parent}" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_WRITE GROUP_EXECUTE
    WORLD_READ WORLD_WRITE WORLD_EXECUTE)
  cp_run_expect_fail("configure must refuse unsafe shared TMPDIR"
    "${CMAKE_COMMAND}" -E env "TMPDIR=${shared_parent}"
    "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${work}/shared-build"
    -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOPPERLINE_REAL_KICAD_TESTS=OFF)
  file(CHMOD "${shared_parent}" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endif()
file(GLOB shared_entries "${shared_parent}/copperline-test-*")
if(shared_entries)
  message(FATAL_ERROR "Unsafe shared parent received a test root: ${shared_entries}")
endif()

if(UNIX AND NOT WIN32)
  find_program(CHMOD_EXE chmod)
  if(NOT CHMOD_EXE)
    message(FATAL_ERROR "unit_cmake_config requires chmod")
  endif()
  function(cp_make_symlink target link label)
    file(CREATE_LINK "${target}" "${link}" RESULT link_result SYMBOLIC)
    if(NOT link_result STREQUAL "0")
      message(FATAL_ERROR "${label}: symbolic link creation failed: ${link_result}")
    endif()
  endfunction()

  # A symlink parent must be checked by the resolved directory owner and mode.
  set(safe_target "${work}/symlink-safe-target")
  file(MAKE_DIRECTORY "${safe_target}")
  file(CHMOD "${safe_target}" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  set(safe_parent_link "${work}/symlink-safe-parent")
  cp_make_symlink("${safe_target}" "${safe_parent_link}"
    "safe symlink parent")
  cp_run("${CMAKE_COMMAND};-E;env;TMPDIR=${safe_parent_link};${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${work}/symlink-safe-build;-G;Ninja;-DCMAKE_BUILD_TYPE=Release;-DCOPPERLINE_REAL_KICAD_TESTS=OFF")
  cp_read_root("${work}/symlink-safe-build" symlink_safe_root)
  if(NOT symlink_safe_root MATCHES "/symlink-safe-parent/copperline-test-")
    message(FATAL_ERROR "Symlink parent test root was not created through TMPDIR: ${symlink_safe_root}")
  endif()
  cp_remove_root("${symlink_safe_root}")

  set(unsafe_target "${work}/symlink-unsafe-target")
  file(MAKE_DIRECTORY "${unsafe_target}")
  file(CHMOD "${unsafe_target}" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_WRITE GROUP_EXECUTE
    WORLD_READ WORLD_WRITE WORLD_EXECUTE)
  set(unsafe_parent_link "${work}/symlink-unsafe-parent")
  cp_make_symlink("${unsafe_target}" "${unsafe_parent_link}"
    "unsafe symlink parent")
  cp_run_expect_fail("configure must refuse unsafe symlink TMPDIR target"
    "${CMAKE_COMMAND}" -E env "TMPDIR=${unsafe_parent_link}"
    "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${work}/symlink-unsafe-build"
    -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOPPERLINE_REAL_KICAD_TESTS=OFF)
  file(GLOB unsafe_entries "${unsafe_target}/copperline-test-*")
  if(unsafe_entries)
    message(FATAL_ERROR "Unsafe symlink parent target received a test root: ${unsafe_entries}")
  endif()

  set(sticky_parent "${work}/sticky-parent")
  file(MAKE_DIRECTORY "${sticky_parent}")
  execute_process(COMMAND "${CHMOD_EXE}" 1777 "${sticky_parent}"
    RESULT_VARIABLE sticky_chmod_result
    OUTPUT_QUIET ERROR_QUIET)
  if(NOT sticky_chmod_result EQUAL 0)
    message(FATAL_ERROR "Cannot make sticky shared test parent")
  endif()
  cp_run("${CMAKE_COMMAND};-E;env;TMPDIR=${sticky_parent};${CMAKE_COMMAND};-S;${SOURCE_DIR};-B;${work}/sticky-build;-G;Ninja;-DCMAKE_BUILD_TYPE=Release;-DCOPPERLINE_REAL_KICAD_TESTS=OFF")
  cp_read_root("${work}/sticky-build" sticky_root)
  cp_remove_root("${sticky_root}")
  if(EXISTS "${sticky_root}")
    message(FATAL_ERROR "Cleanup fixture left an accepted sticky-parent root")
  endif()
endif()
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
message(STATUS "PASS unit_cmake_config")
