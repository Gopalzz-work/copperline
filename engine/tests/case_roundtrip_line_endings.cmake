# LF, CRLF and mixed line endings, with and without a line end at the end of
# the file. A copy keeps every byte. An edit changes only the value bytes.
# All comparisons use hexadecimal text, so the host text mode cannot hide a
# change.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/roundtrip-line-endings")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
set(files endings.kicad_pro endings.kicad_sch child.kicad_sch
  endings-local.kicad_sym sym-lib-table fp-lib-table)
set(styles lf lf-no-final crlf crlf-no-final mixed mixed-no-final)

function(cp_count text pattern out_var)
  string(REGEX MATCHALL "${pattern}" matches "${text}")
  list(LENGTH matches count)
  set(${out_var} "${count}" PARENT_SCOPE)
endfunction()

# Fail if a checkout changed the fixture. The files are ASCII, so a pattern
# cannot match across two half bytes.
function(cp_check_style path style)
  file(READ "${path}" hex HEX)
  cp_count("${hex}" "0a" lf)
  cp_count("${hex}" "0d" cr)
  cp_count("${hex}" "0d0a" crlf)
  if(lf EQUAL 0)
    set(found none)
  elseif(cr EQUAL 0)
    set(found lf)
  elseif(cr EQUAL crlf AND lf EQUAL crlf)
    set(found crlf)
  elseif(cr EQUAL crlf)
    set(found mixed)
  else()
    set(found other)
  endif()
  if(NOT style MATCHES "^${found}(-no-final)?$")
    message(FATAL_ERROR
      "fixture line endings changed: ${path}: LF ${lf}, CR ${cr}, CRLF ${crlf}")
  endif()
  set(has_final FALSE)
  if(hex MATCHES "0a$")
    set(has_final TRUE)
  endif()
  if((style MATCHES "no-final" AND has_final)
     OR (NOT style MATCHES "no-final" AND NOT has_final))
    message(FATAL_ERROR "fixture end of file changed: ${path}")
  endif()
endfunction()

function(cp_endings_run label out_var)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res ${ARGN})
  cp_assert_eq("${res}" "0" "${label} exit (${out}${err})")
  cp_assert_empty_stderr("${err}" "${label}")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# STORED is the text in the file: a backslash in the value has an escape.
function(cp_endings_edit style sheet reference old new stored name)
  set(source "${FIXTURES}/line-endings/${style}")
  set(copy "${base}/${style}-${name}")
  set(label "${style} ${sheet} ${name}")
  cp_endings_run("${label}" out roundtrip "${source}" --copy "${copy}"
    --edit-sheet "${sheet}" --edit-ref "${reference}" --edit-value "${new}")
  cp_json_assert_eq("${out}" "${old}" "${label} old value" "edit" "old_value")
  cp_json_assert_eq("${out}" "1" "${label} instances" "edit" "instance_count")
  cp_json_length("${out}" changed "changed_files")
  cp_assert_eq("${changed}" "1" "${label} changed files")
  file(READ "${source}/${sheet}" before HEX)
  file(READ "${copy}/${sheet}" after HEX)
  string(HEX "\"Value\" \"${old}\"" old_hex)
  string(HEX "\"Value\" \"${stored}\"" new_hex)
  string(FIND "${before}" "${old_hex}" first)
  string(FIND "${before}" "${old_hex}" last REVERSE)
  if(first EQUAL -1 OR NOT first EQUAL last)
    message(FATAL_ERROR "${label}: the old value is not unique")
  endif()
  string(REPLACE "${old_hex}" "${new_hex}" wanted "${before}")
  if(NOT after STREQUAL wanted)
    message(FATAL_ERROR "${label}: bytes other than the value changed")
  endif()
  foreach(file IN LISTS files)
    if(NOT file STREQUAL sheet)
      cp_assert_file_equal("${source}/${file}" "${copy}/${file}"
        "${label} unrelated ${file}")
    endif()
  endforeach()
  file(REMOVE_RECURSE "${copy}")
endfunction()

string(REPEAT "x" 511 longest)
foreach(style IN LISTS styles)
  set(source "${FIXTURES}/line-endings/${style}")
  foreach(file IN LISTS files)
    cp_check_style("${source}/${file}" "${style}")
  endforeach()
  cp_snapshot("${source}" before)
  cp_endings_run("${style} no-op" out roundtrip "${source}"
    --copy "${base}/${style}-noop")
  cp_json_length("${out}" changed "changed_files")
  cp_assert_eq("${changed}" "0" "${style} no-op changed files")
  cp_snapshot("${base}/${style}-noop" copied)
  cp_assert_unchanged("${before}" "${copied}" "${style} no-op bytes")

  cp_endings_edit(${style} child.kicad_sch R2 "4k7" "1" "1" shorter)
  cp_endings_edit(${style} child.kicad_sch R2 "4k7" "5k6" "5k6" equal)
  cp_endings_edit(${style} child.kicad_sch R2 "4k7" "\\" "\\\\" escaped)
  cp_endings_edit(${style} child.kicad_sch R2 "4k7" "1\"a\"" "1\\\"a\\\""
    quoted)
  cp_endings_edit(${style} child.kicad_sch R2 "4k7" "${longest}" "${longest}"
    longest)
  cp_endings_edit(${style} endings.kicad_sch R1 "10k" "1" "1" shorter)
  cp_endings_edit(${style} endings.kicad_sch R1 "10k" "100k 1%" "100k 1%" longer)
  cp_snapshot("${source}" after)
  cp_assert_unchanged("${before}" "${after}" "${style} source")
endforeach()

# Git on Windows can convert text files at checkout. Do such a checkout here
# and require identical fixture and replay bytes. Without the repository rules
# the same checkout must change the bytes, or this proof has no value.
find_program(git_program git REQUIRED)
file(WRITE "${base}/gitconfig" "")
set(git_trace "${base}/git-trace.json")
# Git before 2.36 does not write its flushes in the trace, so only their check is
# not possible there.
execute_process(COMMAND "${git_program}" --version
  RESULT_VARIABLE git_result OUTPUT_VARIABLE git_version TIMEOUT 30)
if(NOT "${git_result}" STREQUAL "0"
   OR NOT "${git_version}" MATCHES "^git version ([0-9]+\\.[0-9]+)")
  message(FATAL_ERROR "git --version: ${git_result} ${git_version}")
endif()
set(git_version "${CMAKE_MATCH_1}")
set(git_counts TRUE)
if(git_version VERSION_LESS 2.36)
  set(git_counts FALSE)
  message(STATUS "SKIP only the check of the flushes: Git ${git_version} does not write them in its trace, and 2.36 is necessary")
endif()

# Add the counts of all flushes. Git 2.36 and 2.37 also write a count of 0. Later
# versions write an event only for another count, first as "data" and then as
# "counter". The result is "unknown" for an event without a count.
function(cp_git_flushes trace out_var)
  cp_count("${trace}" "\"category\":\"fsync\"" events)
  string(REGEX MATCHALL
    "\"category\":\"fsync\",\"(key|name)\":\"[^\"]*\",\"(value|count)\":\"?[0-9]+"
    counts "${trace}")
  list(LENGTH counts known)
  set(sum 0)
  foreach(count IN LISTS counts)
    string(REGEX REPLACE "^.*[^0-9]" "" count "${count}")
    math(EXPR sum "${sum} + ${count}")
  endforeach()
  if(NOT known EQUAL events)
    set(sum "unknown")
  endif()
  set(${out_var} "${sum}" PARENT_SCOPE)
endfunction()

# One sample for each form of the trace.
set(git_data "\"category\":\"fsync\",\"key\":\"fsync/hardware-flush\",\"value\"")
set(git_counter "\"category\":\"fsync\",\"name\":\"hardware-flush\",\"count\"")
foreach(sample IN ITEMS
    "0|{\"event\":\"exit\",\"code\":0}"
    "0|{\"event\":\"data\",${git_data}:\"0\"}\n{\"event\":\"data\",${git_data}:\"0\"}"
    "12|{\"event\":\"data\",${git_data}:\"0\"}\n{\"event\":\"data\",${git_data}:\"12\"}"
    "10|{\"event\":\"counter\",${git_counter}:10}"
    "unknown|{\"event\":\"counter\",${git_counter}:null}")
  string(REGEX MATCH "^[^|]*" wanted "${sample}")
  cp_git_flushes("${sample}" found)
  cp_assert_eq("${found}" "${wanted}" "flushes in ${sample}")
endforeach()

# Git for Windows waits for the disk after it writes each new object. With some
# hundred files, "git add" can then need more than 30 seconds on a slow disk.
# These repositories are temporary, so Git must not flush them. Git for Windows
# turns on the older setting core.fsyncObjectFiles, which is stronger than
# core.fsync, so both are necessary. The trace of Git counts these waits. More
# files need more time on a busy machine, so a Git command also has its own time
# limit.
function(cp_git repository fsync flushes)
  file(REMOVE "${git_trace}")
  set(CP_RUN_TIMEOUT 120)
  cp_run("${repository}" out err res "${CMAKE_COMMAND}" -E env
    --unset=GIT_DIR --unset=GIT_WORK_TREE --unset=GIT_INDEX_FILE
    GIT_CONFIG_NOSYSTEM=1 "GIT_CONFIG_GLOBAL=${base}/gitconfig"
    "GIT_TRACE2_EVENT=${git_trace}"
    "${git_program}" -c core.autocrlf=true -c core.safecrlf=false
    -c core.fsyncObjectFiles=false -c "core.fsync=${fsync}" ${ARGN})
  cp_assert_eq("${res}" "0" "git ${ARGN} (${out}${err})")
  if(NOT git_counts)
    return()
  endif()
  file(READ "${git_trace}" trace)
  if(NOT trace MATCHES "\"event\":\"exit\"")
    message(FATAL_ERROR "git ${ARGN}: the trace is not complete")
  endif()
  cp_git_flushes("${trace}" count)
  if("${count}" STREQUAL "unknown")
    message(FATAL_ERROR "git ${ARGN}: the trace has a flush without a count")
  endif()
  set(found FALSE)
  if(count GREATER 0)
    set(found TRUE)
  endif()
  cp_assert_eq("${found}" "${flushes}" "git ${ARGN} with core.fsync=${fsync} flushes: ${count}")
endfunction()

# The trace must show the flushes when they are on, or its silence below has no
# value.
cp_make_empty("${base}/git-flush")
file(WRITE "${base}/git-flush/file.txt" "one\n")
cp_git("${base}/git-flush" none FALSE init -q)
cp_git("${base}/git-flush" loose-object TRUE add -A)
file(REMOVE_RECURSE "${base}/git-flush")

set(kept_dirs fixtures engine/fuzz/corpus)
foreach(mode rules control)
  set(repository "${base}/git-${mode}")
  cp_make_empty("${repository}")
  if(mode STREQUAL "rules")
    file(COPY "${SOURCE_DIR}/.gitattributes" DESTINATION "${repository}")
  endif()
  file(COPY "${SOURCE_DIR}/fixtures" DESTINATION "${repository}")
  file(COPY "${SOURCE_DIR}/engine/fuzz/corpus"
    DESTINATION "${repository}/engine/fuzz")
  set(before "")
  foreach(dir IN LISTS kept_dirs)
    cp_snapshot("${repository}/${dir}" part)
    string(APPEND before "${dir}\n${part}")
  endforeach()
  cp_git("${repository}" none FALSE init -q)
  cp_git("${repository}" none FALSE add -A)
  foreach(dir IN LISTS kept_dirs)
    file(REMOVE_RECURSE "${repository}/${dir}")
  endforeach()
  cp_git("${repository}" none FALSE checkout-index -a -f)
  set(after "")
  foreach(dir IN LISTS kept_dirs)
    cp_snapshot("${repository}/${dir}" part)
    string(APPEND after "${dir}\n${part}")
  endforeach()
  if(mode STREQUAL "rules")
    cp_assert_unchanged("${before}" "${after}" "checkout with conversion")
  elseif(before STREQUAL after)
    message(FATAL_ERROR "the control checkout did not convert line endings")
  endif()
  # Git makes its object files read-only. Do not leave them for the cleanup.
  file(REMOVE_RECURSE "${repository}")
  if(EXISTS "${repository}")
    message(FATAL_ERROR "the test repository was not removed: ${repository}")
  endif()
endforeach()

message(STATUS "PASS installed_roundtrip_line_endings")
