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
cp_install_stub("${base}/other" "10.0.8"
  "0000000000000000000000000000000000000000")
file(COPY "${base}/pin/panel" DESTINATION "${base}")
file(COPY "${base}/pin/panel/" DESTINATION "${base}/next")
set(CP_RUN_TIMEOUT 280)
cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "COPPERLINE_KICAD_TIMEOUT_MS=" "${SESSION_TESTS}" "${base}" "${EXE_SUFFIX}")
cp_assert_eq("${result}" "0" "warm session:\n${out}${err}")
message(STATUS "${out}")
