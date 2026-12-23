# Inspect KiCad board files with the installed command. KiCad is not needed.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/board-inspect")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
set(boards "${FIXTURES}/boards/kicad-10")
file(COPY "${boards}/current/all-objects.kicad_pcb" "${boards}/current/zone-defaults.kicad_pcb"
  "${boards}/legacy/legacy-items.kicad_pcb" DESTINATION "${base}/in")
cp_snapshot("${base}/in" before)

macro(cp_inspect path)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${path}" ${ARGN})
  cp_assert_empty_stderr("${err}" "inspect ${path}")
endmacro()

cp_inspect("${base}/in/all-objects.kicad_pcb")
cp_assert_eq("${res}" "0" "inspect exit (${out})")
cp_json_assert_eq("${out}" "copperline.board-inspect.v1" "schema" "schema")
cp_json_assert_on("${out}" "ok" "ok")
cp_json_assert_eq("${out}" "inspect" "operation" "operation")
cp_json_assert_eq("${out}" "${base}/in/all-objects.kicad_pcb" "file" "board" "file")
file(SIZE "${base}/in/all-objects.kicad_pcb" size)
cp_json_assert_eq("${out}" "${size}" "bytes" "board" "bytes")
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "hash" "board" "hash")
cp_json_assert_eq("${out}" "20260206" "format" "board" "format")
cp_json_assert_eq("${out}" "pcbnew" "generator" "board" "generator")
cp_json_assert_eq("${out}" "10.0" "generator version" "board" "generator_version")
cp_json_assert_eq("${out}" "kicad-10" "profile" "board" "profile")
cp_json_assert_off("${out}" "read only" "board" "read_only")
cp_json_assert_eq("${out}" "" "no read-only reason" "board" "read_only_reason")
# Count the objects again from their indentation in the file.
file(READ "${base}/in/all-objects.kicad_pcb" text)
foreach(object footprint segment arc via zone gr_line gr_text table dimension group generated)
  string(REGEX MATCHALL "\n\t\\(${object}[ \n]" found "${text}")
  list(LENGTH found count)
  if(count LESS 1)
    message(FATAL_ERROR "The fixture has no ${object}")
  endif()
  cp_json_assert_eq("${out}" "${count}" "count of ${object}" "counts" "${object}")
endforeach()
string(REGEX MATCHALL "\n\t\t\\(pad " found "${text}")
list(LENGTH found count)
cp_json_assert_eq("${out}" "${count}" "count of pads" "counts" "pad")

cp_json_assert_eq("${out}" "0" "KiCad skips no item that it wrote" "skipped_items" "total")

foreach(board zone-defaults legacy-items)
  cp_inspect("${base}/in/${board}.kicad_pcb")
  cp_assert_eq("${res}" "0" "inspect ${board} (${out})")
endforeach()
# An old "module" list is a footprint. The legacy board has one, and its pads.
file(READ "${base}/in/legacy-items.kicad_pcb" text)
string(REGEX MATCHALL "\\((module|footprint) " found "${text}")
list(LENGTH found count)
cp_assert_eq("${count}" "1" "modules in the legacy board")
cp_json_assert_eq("${out}" "1" "a module is a footprint" "counts" "footprint")
# The report names only the lists that KiCad does not read. An old plot option
# that KiCad still reads is a legacy item, not a skipped item.
cp_json_length("${out}" count "skipped_items" "items")
set(skipped "")
math(EXPR last "${count}-1")
foreach(index RANGE 0 ${last})
  string(JSON path GET "${out}" "skipped_items" "items" ${index} "path")
  list(APPEND skipped "${path}")
endforeach()
cp_assert_eq("${skipped}" "kicad_pcb/general/links;kicad_pcb/setup/stackup/layer/future;kicad_pcb/setup/stackup/future;kicad_pcb/setup/pcbplotparams/linewidth;kicad_pcb/module/units/unit/future;kicad_pcb/module/units/future"
  "skipped items in the legacy board")
file(WRITE "${base}/modules.kicad_pcb" "(kicad_pcb (version 20260206) (generator \"pcbnew\")
  (module \"a\" (pad \"1\" smd rect)) (footprint \"b\") (module \"c\" (pad \"1\" smd rect)))\n")
cp_inspect("${base}/modules.kicad_pcb")
cp_json_assert_eq("${out}" "3" "modules and footprints" "counts" "footprint")
cp_json_assert_eq("${out}" "2" "pads of modules" "counts" "pad")

# KiCad skips an unknown list in these places. The report names each one, so a
# new item of a new KiCad version is visible there also.
file(WRITE "${base}/skipped.kicad_pcb" "(kicad_pcb (version 20260206) (generator \"pcbnew\")
\t(general (thickness 1.6) (new_a 1))
\t(setup (stackup (new_b 1) (new_b 2)) (pcbplotparams (new_c yes)))
\t(footprint \"f\" (units (new_d \"x\")))
)\n")
cp_inspect("${base}/skipped.kicad_pcb")
cp_assert_eq("${res}" "0" "inspect a board with skipped items (${out})")
cp_json_assert_eq("${out}" "5" "total of skipped items" "skipped_items" "total")
cp_json_length("${out}" count "skipped_items" "items")
cp_assert_eq("${count}" "4" "distinct skipped items")
foreach(expected "0;kicad_pcb/general/new_a;2;28;1" "1;kicad_pcb/setup/stackup/new_b;3;19;2"
    "2;kicad_pcb/setup/pcbplotparams/new_c;3;55;1" "3;kicad_pcb/footprint/units/new_d;4;25;1")
  list(GET expected 0 index)
  list(GET expected 1 path)
  list(GET expected 2 line)
  list(GET expected 3 column)
  list(GET expected 4 count)
  cp_json_assert_eq("${out}" "${path}" "skipped path ${index}" "skipped_items" "items" ${index} "path")
  cp_json_assert_eq("${out}" "${line}" "skipped line ${index}" "skipped_items" "items" ${index} "line")
  cp_json_assert_eq("${out}" "${column}" "skipped column ${index}" "skipped_items" "items" ${index} "column")
  cp_json_assert_eq("${out}" "${count}" "skipped count ${index}" "skipped_items" "items" ${index} "count")
endforeach()
file(COPY_FILE "${base}/in/zone-defaults.kicad_pcb" "${base}/UPPER.KICAD_PCB")
cp_inspect("${base}/UPPER.KICAD_PCB")
cp_assert_eq("${res}" "0" "inspect a file with an uppercase extension (${out})")

# A directory is a project, also when its name looks like a board.
file(MAKE_DIRECTORY "${base}/dir.kicad_pcb")
cp_inspect("${base}/dir.kicad_pcb")
cp_json_assert_eq("${out}" "copperline.inspect.v1" "a directory is a project" "schema")

# Other formats: name the format, the KiCad version and the way forward. The
# newest format comes from the data, so a new version does not change this test.
# An older board is converted to the newest format that has a writer.
cp_newest_board_format("${SOURCE_DIR}/profiles" newest newest_kicad upgrade_kicad)
file(WRITE "${base}/old.kicad_pcb"
  "(kicad_pcb (version 20240108) (generator \"pcbnew\") (generator_version \"8.0\") (net 0 \"\"))\n")
cp_inspect("${base}/old.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_older "older format")
cp_json_assert_match("${out}" "format 20240108, saved by pcbnew 8\\.0\\. .*reads is ${newest} \\(KiCad ${newest_kicad}\\)"
  "older format message" "error" "message")
cp_json_assert_match("${out}" "^Copy the board\\. Then run 'kicad-cli pcb upgrade --force <copy>' with KiCad ${upgrade_kicad} "
  "older format recovery" "error" "recovery")
file(WRITE "${base}/new.kicad_pcb"
  "(kicad_pcb (version 29991231) (generator \"pcbnew\") (generator_version \"99.9\") (future))\n")
cp_inspect("${base}/new.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_newer "newer format")
cp_json_assert_match("${out}" "format 29991231, saved by pcbnew 99\\.9\\. .*reads is ${newest}"
  "newer format message" "error" "message")
cp_json_assert_eq("${out}" "29991231" "found format" "board" "format")

# A generator or version that the profile does not list.
file(WRITE "${base}/tool.kicad_pcb"
  "(kicad_pcb (version 20260206) (generator \"tool\") (generator_version \"10.0\"))\n")
cp_inspect("${base}/tool.kicad_pcb")
cp_assert_eq("${res}" "0" "inspect a read-only board (${out})")
cp_json_assert_on("${out}" "read-only board" "board" "read_only")
cp_json_assert_match("${out}" "generator and version" "read-only reason" "board" "read_only_reason")

# Unknown items: all distinct items with place and count.
file(WRITE "${base}/unknown.kicad_pcb" "(kicad_pcb
\t(version 20260206)
\t(generator \"pcbnew\")
\t(generator_version \"10.0\")
\t(footprint \"a\"
\t\t(pad \"1\" smd rect (future 1))
\t\t(pad \"2\" smd blob (future 2))
\t)
\t(segment (start 1 2 3))
)
")
cp_inspect("${base}/unknown.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format unknown_board_items "unknown items")
cp_json_assert_eq("${out}" "4" "unknown total" "unknown_items" "total")
cp_json_assert_off("${out}" "unknown list is complete" "unknown_items" "truncated")
cp_json_length("${out}" count "unknown_items" "items")
cp_assert_eq("${count}" "3" "distinct unknown items")
foreach(expected "0;list;kicad_pcb/footprint/pad/future;6;22;2" "1;word;kicad_pcb/footprint/pad/blob;7;16;1"
    "2;value;kicad_pcb/segment/start/3;9;22;1")
  list(GET expected 0 index)
  list(GET expected 1 kind)
  list(GET expected 2 path)
  list(GET expected 3 line)
  list(GET expected 4 column)
  list(GET expected 5 count)
  cp_json_assert_eq("${out}" "${kind}" "kind ${index}" "unknown_items" "items" ${index} "kind")
  cp_json_assert_eq("${out}" "${path}" "path ${index}" "unknown_items" "items" ${index} "path")
  cp_json_assert_eq("${out}" "${line}" "line ${index}" "unknown_items" "items" ${index} "line")
  cp_json_assert_eq("${out}" "${column}" "column ${index}" "unknown_items" "items" ${index} "column")
  cp_json_assert_eq("${out}" "${count}" "count ${index}" "unknown_items" "items" ${index} "count")
endforeach()

# Malformed files name the line and column.
file(WRITE "${base}/cut.kicad_pcb"
  "(kicad_pcb (version 20260206) (generator \"pcbnew\")\n\t(segment (start 1 2")
cp_inspect("${base}/cut.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input malformed_board "truncated board")
cp_json_assert_eq("${out}" "2" "truncated line" "error" "line")
cp_json_assert_eq("${out}" "21" "truncated column" "error" "column")
file(WRITE "${base}/text.kicad_pcb" "not a board\n")
cp_inspect("${base}/text.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input not_a_board "text file")
file(WRITE "${base}/zero.kicad_pcb" "")
cp_inspect("${base}/zero.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input not_a_board "empty file")
cp_inspect("${base}/absent.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input missing_board "missing file")

# Usage errors.
cp_inspect("${base}/in/all-objects.kicad_pcb" --edit-sheet a)
cp_expect_error("${res}" "${out}" 2 invalid_input usage "a project option")
cp_inspect("${base}/in/all-objects.kicad_pcb" "${base}/in/zone-defaults.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input usage "two boards")
cp_inspect("${base}/in/all-objects.kicad_pcb" --copy "${base}/x.kicad_pcb")
cp_expect_error("${res}" "${out}" 2 invalid_input usage "a round-trip option")

# A report that cannot be written is a failure.
if(EXISTS "/dev/full")
  execute_process(COMMAND sh -c "exec \"$1\" inspect \"$2\" > /dev/full" sh
      "${CLI}" "${base}/in/all-objects.kicad_pcb"
    RESULT_VARIABLE res TIMEOUT 30)
  cp_assert_eq("${res}" "1" "a full output device")
endif()

cp_snapshot("${base}/in" after)
cp_assert_unchanged("${before}" "${after}" "inspect keeps its input")
message(STATUS "PASS installed_board_inspect")
