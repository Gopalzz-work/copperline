# C2: a copy without an edit has the same bytes as the original.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/board-copy")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/out")
set(boards "${FIXTURES}/boards/kicad-10")
file(COPY "${boards}/current/all-objects.kicad_pcb" "${boards}/current/zone-defaults.kicad_pcb"
  "${boards}/legacy/legacy-items.kicad_pcb" DESTINATION "${base}/in")

file(READ "${boards}/current/all-objects.kicad_pcb" text)
cp_write_crlf("${base}/in/crlf.kicad_pcb" "${text}")
file(READ "${base}/in/crlf.kicad_pcb" hex LIMIT 64 HEX)
cp_assert_match("${hex}" "0d0a" "the CRLF board has CRLF line ends")
file(READ "${boards}/current/all-objects.kicad_pcb" text)
string(REGEX REPLACE "[\r\n]+$" "" text "${text}")
file(WRITE "${base}/in/no-final-newline.kicad_pcb" "${text}")
string(REPLACE "\t(segment" "  # a comment ( \"\n\t(segment" text "${text}")
file(WRITE "${base}/in/comments.kicad_pcb" "# first line\n${text}\n\n# last line")
file(WRITE "${base}/in/odd-format.kicad_pcb"
  "( kicad_pcb(version 20260206)(generator pcbnew) (generator_version \"10.0\")\n\n\n"
  "(gr_line(start 1.50 +0)(end 1e1 .5)(layer F.Cu)(stroke(width 0.10)(type solid)))\t)\t\n\n")
file(WRITE "${base}/in/other-tool.kicad_pcb"
  "(kicad_pcb (version 20260206) (generator \"other tool\") (generator_version \"1\"))\n")
file(READ "${base}/in/zone-defaults.kicad_pcb" text)
cp_assert_match("${text}" "\\(embedded_files" "a fixture has an embedded file")
cp_snapshot("${base}/in" before)

file(GLOB inputs "${base}/in/*.kicad_pcb")
list(LENGTH inputs count)
cp_assert_eq("${count}" "8" "board count")
foreach(input IN LISTS inputs)
  get_filename_component(name "${input}" NAME)
  if("${name}" STREQUAL "odd-format.kicad_pcb")
    # KiCad cannot read a coordinate with a plus sign.
    cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${input}"
      --copy "${base}/out/${name}")
    cp_expect_error("${res}" "${out}" 2 invalid_input malformed_board "a plus sign")
    cp_assert_no_partial_output("${base}/out/${name}" "a plus sign")
    file(READ "${input}" text)
    string(REPLACE "+0" "0" text "${text}")
    file(WRITE "${base}/odd.kicad_pcb" "${text}")
    set(input "${base}/odd.kicad_pcb")
  endif()
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${input}"
    --copy "${base}/out/${name}")
  cp_assert_eq("${res}" "0" "copy ${name} (${err}${out})")
  cp_assert_empty_stderr("${err}" "copy ${name}")
  cp_assert_file_equal("${input}" "${base}/out/${name}" "copy ${name}")
  cp_assert_published("${base}/out/${name}" "copy ${name}")
  cp_json_assert_eq("${out}" "copperline.board-copy.v1" "schema" "schema")
  cp_json_assert_on("${out}" "ok" "ok")
  cp_json_assert_on("${out}" "identical" "copy" "identical")
  cp_json_assert_type("${out}" "NULL" "no edit" "edit")
  cp_json_get(source_hash error "${out}" "board" "hash")
  cp_json_assert_eq("${out}" "${source_hash}" "hash of the copy" "copy" "hash")
  if("${name}" STREQUAL "other-tool.kicad_pcb")
    cp_json_assert_on("${out}" "read-only board" "board" "read_only")
  endif()
endforeach()

# A plain file name is a file in the current directory.
file(COPY_FILE "${base}/in/all-objects.kicad_pcb" "${base}/cwd/local.kicad_pcb")
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip local.kicad_pcb
  --copy local-copy.kicad_pcb)
cp_assert_eq("${res}" "0" "copy in the current directory (${out})")
cp_assert_file_equal("${base}/cwd/local.kicad_pcb" "${base}/cwd/local-copy.kicad_pcb"
  "copy in the current directory")

cp_snapshot("${base}/in" after)
cp_assert_unchanged("${before}" "${after}" "a copy keeps its input")
message(STATUS "PASS installed_board_copy")
