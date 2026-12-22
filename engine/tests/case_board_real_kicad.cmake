# Compare Copperline with the real KiCad. KiCad must keep an edited track when
# it saves the board again, and both programs must accept and refuse the same
# items.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
if(NOT DEFINED REAL_KICAD_CLI OR NOT EXISTS "${REAL_KICAD_CLI}")
  message(FATAL_ERROR "REAL_KICAD_CLI is required")
endif()

set(base "${WORK}/board-real-kicad")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/home")
set(source "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb")
set(segment "11111111-aaaa-4aaa-8aaa-000000000001")

# Save a file again with KiCad. KiCad returns an error when it cannot read it.
function(cp_kicad_save path out_result)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "HOME=${base}/home" "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home"
      "${REAL_KICAD_CLI}" pcb upgrade --force "${path}"
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  set(${out_result} "${result}" PARENT_SCOPE)
endfunction()

# The fixtures are what KiCad saves.
foreach(name all-objects zone-defaults)
  file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/${name}.kicad_pcb" "${base}/${name}.kicad_pcb")
  cp_kicad_save("${base}/${name}.kicad_pcb" result)
  cp_assert_eq("${result}" "0" "KiCad saves ${name}")
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${base}/${name}.kicad_pcb")
  cp_assert_eq("${res}" "0" "read ${name} after KiCad saved it (${out})")
endforeach()

# KiCad keeps the edited track. The rest is equal to KiCad's own save of the
# board without the edit.
cp_run_no_cli("${base}/empty" "${base}/cwd" out err res roundtrip "${source}"
  --copy "${base}/edited.kicad_pcb" --edit-track "${segment}" --edit-width 0.3)
cp_assert_eq("${res}" "0" "edit the track (${out})")
cp_kicad_save("${base}/edited.kicad_pcb" result)
cp_assert_eq("${result}" "0" "KiCad saves the edited board")
cp_board_with_width("${base}/all-objects.kicad_pcb" segment "${segment}" 0.25 0.3 expected)
file(READ "${base}/edited.kicad_pcb" got)
# KiCad gives zones without a UUID a new order in each save. Compare the sorted
# objects of the board.
foreach(side expected got)
  string(REPLACE ";" "<semicolon>" objects "${${side}}")
  string(REPLACE "[" "<open>" objects "${objects}")
  string(REPLACE "]" "<close>" objects "${objects}")
  string(REPLACE "\\" "<backslash>" objects "${objects}")
  string(REPLACE "\n\t(" ";(" objects "${objects}")
  string(REGEX REPLACE "\n\\)[\r\n]*$" "" objects "${objects}")
  list(LENGTH objects ${side}_count)
  list(SORT objects)
  set(${side}_objects "${objects}")
endforeach()
if(expected_count LESS 40 OR NOT "${got_objects}" STREQUAL "${expected_objects}")
  message(FATAL_ERROR "KiCad changed more than the edited track (${expected_count} and ${got_count} objects)")
endif()

# Accepted and refused items. Each case adds one item to a small board.
set(good "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (net \"\") (uuid \"22222222-0000-4000-8000-000000000001\"))")
set(accepted
  "${good}"
  "\n# a comment ( \"\n${good}"
  "(segment (start 1e0 2.) (end .3e1 4) (width 0.2) (layer F.Cu))"
  "(segment (start -99999999 2) (end 3 99999999999) (width 0.2) (layer \"F.Cu\"))"
  "(gr_text \"a\\\"b\\\\ \\x41 \\101\" (at 0 0) (layer \"F.Cu\") (effects (font (size 1 1) (thickness 0.1))))"
  "(net_class \"Default\" \"\" (clearance 0.2) (trace_width 0.2) (via_dia 0.6) (via_drill 0.3))"
  "(segment locked (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\"))")
set(refused
  "(future_item 1)"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (future_item 1))"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (drill 0.3))"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") future)"
  "(segment (start 1 2) (end 3 4) (width 0.2) (layer \"F.Cu\") (locked maybe))"
  "(segment (start 1 2 3) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
  "(segment (start +1 2) (end 3 4) (width 0.2) (layer \"F.Cu\"))"
  "(segment (start 1 2) (end 3 1e400) (width 0.2) (layer \"F.Cu\"))"
  "(via (at 1 2) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (width 1))"
  "(gr_line (start 1 2) (end 3 4) (stroke (width 0.1) (type wavy)) (layer \"F.Cu\"))"
  "(gr_text \"a\nb\" (at 0 0) (layer \"F.Cu\"))"
  "(segment (start 1 2)"
  "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\"))")
foreach(kind accepted refused)
  set(index 0)
  foreach(item IN LISTS ${kind})
    set(file "${base}/${kind}-${index}.kicad_pcb")
    file(WRITE "${file}" "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")
(general (thickness 1.6)) (paper \"A4\")
(layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))
(net 0 \"\")
${item}
)\n")
    cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect "${file}")
    cp_kicad_save("${file}" result)
    if("${kind}" STREQUAL "accepted")
      cp_assert_eq("${res}" "0" "Copperline accepts: ${item} (${out})")
      cp_assert_eq("${result}" "0" "KiCad accepts: ${item}")
    elseif("${res}" STREQUAL "0" OR "${result}" STREQUAL "0")
      message(FATAL_ERROR "Both programs must refuse: ${item} (Copperline ${res}, KiCad ${result})")
    endif()
    math(EXPR index "${index}+1")
  endforeach()
endforeach()
message(STATUS "PASS installed_board_real_kicad")
