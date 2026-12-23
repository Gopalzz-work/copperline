# Board copies fail closed: no existing item is replaced or followed, and no
# partial copy stays behind.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/board-faults")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/out")
file(COPY "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb" DESTINATION "${base}/in")
set(source "${base}/in/all-objects.kicad_pcb")
cp_snapshot("${base}/in" before)

macro(cp_copy destination)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${source}"
    --copy "${destination}")
endmacro()

# The destination or its staging name exists.
file(WRITE "${base}/out/exists.kicad_pcb" "keep\n")
cp_copy("${base}/out/exists.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input destination_exists "existing file")
file(READ "${base}/out/exists.kicad_pcb" kept)
cp_assert_eq("${kept}" "keep\n" "the existing file is unchanged")
cp_copy("${source}")
cp_expect_error("${res}" "${out}" 2 invalid_input destination_exists "copy to the source")
file(MAKE_DIRECTORY "${base}/out/dir.kicad_pcb")
cp_copy("${base}/out/dir.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input destination_exists "existing directory")
cp_require_symlink("${base}/out/nowhere.kicad_pcb" "${base}/out/link.kicad_pcb" "dangling link")
cp_copy("${base}/out/link.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input destination_exists "dangling link")
cp_assert_absent("${base}/out/nowhere.kicad_pcb" "the target of the dangling link")
file(MAKE_DIRECTORY "${base}/out/staged.kicad_pcb.copperline-stage")
file(WRITE "${base}/out/staged.kicad_pcb.copperline-stage/keep.txt" "keep\n")
cp_copy("${base}/out/staged.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input staging_exists "existing staging directory")
cp_assert_absent("${base}/out/staged.kicad_pcb" "existing staging directory")
if(NOT EXISTS "${base}/out/staged.kicad_pcb.copperline-stage/keep.txt")
  message(FATAL_ERROR "The existing staging directory was changed")
endif()

# The copy must have the exact extension of a KiCad board.
file(GLOB entries_before "${base}/out/*")
foreach(name copy copy.txt copy.kicad_pcb.bak copykicad_pcb copy.KICAD_PCB copy.kicad_pcb_ copy.kicad_sch)
  cp_copy("${base}/out/${name}")
  cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "the name ${name}")
endforeach()
cp_copy(".kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "only an extension")
file(GLOB entries_after "${base}/out/*")
cp_assert_eq("${entries_after}" "${entries_before}" "a refused name writes nothing")

# The parent directory is not usable, or the name is too long.
cp_copy("${base}/missing/new.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "missing directory")
cp_copy("${base}/out/exists.kicad_pcb/new.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "file as a directory")
cp_copy("${base}/out/")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "no file name")
string(REPEAT "n" 110 long_name)
cp_copy("${base}/out/${long_name}.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input limit_exceeded "long name")

# A copy with the longest name works, also when its path is near its limit. The
# path of the private directory must not need much more. Windows permits only 259
# characters, and there the first copy is already near this limit.
string(REPEAT "n" 100 long_name)
set(deep "${base}/deep")
if(NOT WIN32)
  string(REPEAT "d" 99 part)
  string(LENGTH "${deep}" length)
  while(length LESS 800)
    string(APPEND deep "/${part}")
    string(LENGTH "${deep}" length)
  endwhile()
  math(EXPR left "910 - ${length}")
  string(REPEAT "e" ${left} part)
  string(APPEND deep "/${part}")
endif()
file(MAKE_DIRECTORY "${deep}")
foreach(directory IN ITEMS "${base}/out" "${deep}")
  cp_copy("${directory}/${long_name}.kicad_pcb")
  cp_assert_eq("${res}" "0" "a copy with a name of 110 bytes (${out})")
  cp_assert_file_equal("${source}" "${directory}/${long_name}.kicad_pcb" "a long name")
  file(GLOB entries LIST_DIRECTORIES true "${directory}/copy-*")
  cp_assert_eq("${entries}" "" "the private directory of a long name")
  file(REMOVE "${directory}/${long_name}.kicad_pcb")
endforeach()
file(REMOVE_RECURSE "${base}/deep")

# A cut file is refused by every command.
file(READ "${source}" text)
string(LENGTH "${text}" length)
foreach(part 1 7 50 99)
  math(EXPR cut "${length}*${part}/100")
  string(SUBSTRING "${text}" 0 ${cut} short)
  file(WRITE "${base}/cut.kicad_pcb" "${short}")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${base}/cut.kicad_pcb"
    --copy "${base}/out/cut.kicad_pcb")
  cp_expect_error("${res}" "${out}" 2 invalid_input malformed_board "a file cut at ${part}%")
  cp_assert_no_partial_output("${base}/out/cut.kicad_pcb" "a file cut at ${part}%")
endforeach()

# A short write: the file size limit of the shell stops the copy. The limit also
# applies to a coverage profile, so an instrumented program must not write one.
if(UNIX)
  set(copy "${base}/out/short.kicad_pcb")
  execute_process(COMMAND sh -c
      "trap '' XFSZ; ulimit -f 16; LLVM_PROFILE_FILE=/dev/null exec \"$1\" roundtrip \"$2\" --copy \"$3\"" sh
      "${CLI}" "${source}" "${copy}"
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
  cp_expect_error("${res}" "${out}" 1 io_error write_failed "short write")
  cp_assert_no_partial_output("${copy}" "short write")
endif()

# Faults that only the test build can make.
macro(cp_fault name)
  set(copy "${base}/out/${name}.kicad_pcb")
  cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}" -E env ${ARGN}
    "${FAULT_CLI}" roundtrip "${source}" --copy "${copy}")
  cp_assert_empty_stderr("${err}" "${name}")
endmacro()
cp_fault(memory "COPPERLINE_TEST_BOARD_ALLOC_FAIL=1")
cp_expect_error("${res}" "${out}" 7 environment out_of_memory "no memory")
cp_assert_no_partial_output("${copy}" "no memory")
cp_fault(close-source "COPPERLINE_TEST_FAIL_CLOSE=source:all-objects.kicad_pcb:1")
cp_expect_error("${res}" "${out}" 1 io_error read_close_failed "source close")
cp_assert_no_partial_output("${copy}" "source close")
cp_fault(close-again "COPPERLINE_TEST_FAIL_CLOSE=source:all-objects.kicad_pcb:2")
cp_expect_error("${res}" "${out}" 2 invalid_input source_changed "second source close")
cp_assert_no_partial_output("${copy}" "second source close")
cp_fault(close-copy "COPPERLINE_TEST_FAIL_CLOSE=destination:copy.kicad_pcb:1")
cp_expect_error("${res}" "${out}" 1 io_error write_failed "copy close")
cp_assert_no_partial_output("${copy}" "copy close")

# Another process replaces the staging directory. Its content stays unchanged.
foreach(moment AFTER_CREATE BEFORE_PUBLISH)
  cp_fault("swap-${moment}" "COPPERLINE_TEST_STAGE_SWAP_${moment}=${base}/aside-${moment}")
  cp_expect_error("${res}" "${out}" 1 io_error cleanup_failed "swap ${moment}")
  cp_assert_absent("${copy}" "swap ${moment}")
  file(GLOB entries "${copy}.copperline-stage/*")
  cp_assert_eq("${entries}" "" "the other directory stays empty")
endforeach()
cp_fault(identity "COPPERLINE_TEST_STAGE_IDENTITY_FAIL=1")
cp_expect_error("${res}" "${out}" 1 io_error cleanup_failed "unknown staging identity")
cp_assert_absent("${copy}" "unknown staging identity")

cp_snapshot("${base}/in" after)
cp_assert_unchanged("${before}" "${after}" "failures keep the input")
message(STATUS "PASS installed_board_faults")
