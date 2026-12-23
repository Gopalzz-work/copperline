# Ticket #26: the pinned projects of the benchmark, and the warm session with
# changed files, a changed KiCad and late results. The program changes a copy of
# the smallest project.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/session")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty")

# Each file has the pinned bytes, so all runs measure the same projects.
file(STRINGS "${FIXTURES}/benchmark/projects.sha256" pinned)
set(found "")
foreach(size IN ITEMS panel stress tenfold)
  file(MAKE_DIRECTORY "${base}/pin/${size}")
  cp_run("${base}" out err result "${BENCH_FIXTURE}" "${base}/pin/${size}"
    ${size})
  cp_assert_eq("${result}" "0" "project ${size}: ${err}")
  file(GLOB files RELATIVE "${base}/pin" "${base}/pin/${size}/*")
  list(SORT files)
  foreach(name IN LISTS files)
    file(SHA256 "${base}/pin/${name}" hash)
    list(APPEND found "${hash}  ${name}")
  endforeach()
endforeach()
if(NOT "${found}" STREQUAL "${pinned}")
  list(JOIN found "\n" found)
  cp_fail("The benchmark projects differ from the pinned ones:\n${found}")
endif()
cp_run("${base}" out err result "${BENCH_FIXTURE}" "${base}/pin/panel" large)
cp_assert_eq("${result}" "2" "unknown size")

cp_install_stub("${base}/kicad" "10.0.8" "${part_commit}")
file(STRINGS "${base}/kicad/bin/stub-version.txt" release)
cp_install_stub("${base}/other" "${release}"
  "0000000000000000000000000000000000000000")
# Two installations that the session cannot keep.
cp_install_stub("${base}/broken" "${release}" "${part_commit}")
file(REMOVE "${base}/broken/share/kicad/symbols/Device.kicad_sym")
string(REPEAT "0123456789abcdef" 196608 bytes)
file(APPEND "${base}/broken/bin/kicad-cli${EXE_SUFFIX}" "${bytes}")
cp_install_stub("${base}/script" "${release}" "${part_commit}")
file(WRITE "${base}/script/bin/kicad-cli${EXE_SUFFIX}" "#!/bin/sh\nexit 1\n")
# Three recorded toolchains: the two builds, and one that is not installed.
file(READ "${FIXTURES}/toolchain-recorded.json" text)
string(REGEX REPLACE "\"version\": \"[0-9.]+\""
  "\"version\": \"${release}\"" text "${text}")
string(REGEX REPLACE "\"commit\": \"[0-9a-f]+\""
  "\"commit\": \"${part_commit}\"" text "${text}")
file(WRITE "${base}/recorded-kicad.json" "${text}")
string(REPLACE "${part_commit}" "0000000000000000000000000000000000000000"
  other "${text}")
file(WRITE "${base}/recorded-other.json" "${other}")
string(REPLACE "${part_commit}" "1111111111111111111111111111111111111111"
  other "${text}")
file(WRITE "${base}/recorded-absent.json" "${other}")
file(COPY "${base}/pin/panel" DESTINATION "${base}")
file(COPY "${base}/pin/panel/" DESTINATION "${base}/next")
set(CP_RUN_TIMEOUT 280)
cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "COPPERLINE_KICAD_TIMEOUT_MS=" "${SESSION_TESTS}" "${base}" "${EXE_SUFFIX}")
cp_assert_eq("${result}" "0" "warm session:\n${out}${err}")
message(STATUS "${out}")
