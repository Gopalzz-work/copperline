# Compare the batches of board edits with the real KiCad. KiCad saves each result
# again, and every object must stay the same (acceptance criteria C4 and B7).
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
foreach(required REAL_KICAD_CLI REAL_KICAD_SHARE BATCH_EXE)
  if(NOT DEFINED ${required} OR NOT EXISTS "${${required}}")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

set(source "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb")
set(base "${WORK}/board-batch")
cp_make_empty("${base}")
cp_make_empty("${base}/home")

# KiCad programs that start at the same time cannot share a temporary directory.
function(cp_kicad_save path)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "HOME=${base}/home"
      "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home" "TMPDIR=${base}/home"
      "LC_ALL=C" "${REAL_KICAD_CLI}" pcb upgrade --force "${path}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${result}" "0" "KiCad saves ${path} (${output}${error})")
endfunction()

# Apply the edits and let KiCad save the result. count is the least number of
# edits, so that an empty list cannot pass.
function(cp_batch board name count)
  list(LENGTH ARGN found)
  if(found LESS count)
    message(FATAL_ERROR "The test ${name} has only ${found} edits")
  endif()
  list(JOIN ARGN "\n" text)
  file(WRITE "${base}/${name}.txt" "${text}\n")
  execute_process(COMMAND "${BATCH_EXE}" "${board}" "${base}/${name}.txt"
      "${base}/${name}.kicad_pcb"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${result}" "0" "apply ${name} (${output}${error})")
  file(COPY_FILE "${base}/${name}.kicad_pcb" "${base}/${name}-kicad.kicad_pcb")
  cp_kicad_save("${base}/${name}-kicad.kicad_pcb")
  execute_process(COMMAND "${BATCH_EXE}" compare "${base}/${name}.kicad_pcb"
      "${base}/${name}-kicad.kicad_pcb"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${result}" "0" "KiCad keeps every object of ${name} (${output}${error})")
  if(NOT output MATCHES "objects ([0-9]+) different 0" OR CMAKE_MATCH_1 LESS 5)
    message(FATAL_ERROR "The test ${name} compared no objects: ${output}")
  endif()
endfunction()

# The type and the UUID of each object of the board.
file(READ "${source}" text)
string(REPLACE ";" "<semicolon>" text "${text}")
string(REPLACE "[" "<open>" text "${text}")
string(REPLACE "]" "<close>" text "${text}")
string(REPLACE "\\" "<backslash>" text "${text}")
string(REPLACE "\n\t(" ";(" objects "${text}")
set(prefix "c0b0a1d0-0000-4000-8000-0000000000")
set(unlock)
foreach(edit moves turns flips)
  set(${edit})
endforeach()
foreach(object IN LISTS objects)
  if(NOT object MATCHES "^\\(([a-z_]+)")
    continue()
  endif()
  set(type "${CMAKE_MATCH_1}")
  if(NOT object MATCHES "\n\t\t\\(uuid \"([-0-9a-f]+)\"\\)")
    continue()
  endif()
  set(uuid "${CMAKE_MATCH_1}")
  if(NOT type MATCHES "^(target|point)$")
    list(APPEND unlock "unlock ${uuid}")
  endif()
  # The track 04 belongs to a tuning pattern.
  if(type MATCHES "^(group|generated)$" OR uuid STREQUAL "${prefix}04")
    continue()
  endif()
  list(APPEND moves "move ${uuid} 1.5 -2.25")
  # The footprint 08 has an image, a dimension and a table.
  if(type MATCHES "^(table|image|dimension)$" OR uuid STREQUAL "${prefix}08")
    continue()
  endif()
  list(APPEND turns "rotate ${uuid} 90 10 20")
  # The via 74 has a back drill, and the vias 78 and 79 have a pad stack.
  if(NOT type MATCHES "^(target|point|barcode)$" AND NOT uuid MATCHES "(74|78|79)$")
    list(APPEND flips "flip ${uuid} 10 20")
  endif()
endforeach()

# The board is what KiCad saves, so a comparison finds only our changes.
set(segment "11111111-aaaa-4aaa-8aaa-000000000001")
cp_batch("${source}" track 3 "unlock ${segment}" "width ${segment} 0.33" "lock ${segment}")
cp_batch("${source}" unlock 50 ${unlock})
set(lock ${unlock})
list(TRANSFORM lock REPLACE "^unlock" "lock")
cp_batch("${source}" lock 100 ${unlock} ${lock})
cp_batch("${source}" move 100 ${unlock} ${moves})
cp_batch("${source}" turn 90 ${unlock} ${turns})
cp_batch("${source}" flip 84 ${unlock} ${flips})

cp_batch("${source}" new 15
  "segment 22222222-0000-4000-8000-000000000001 F.Cu GND 0.25 1 1 5 5"
  "segment - B.Cu - 0.3 1 1 5 9"
  "arc 22222222-0000-4000-8000-000000000002 In1.Cu GND 0.25 1 1 2 2 1 3"
  "via 22222222-0000-4000-8000-000000000003 - GND 0.8 0.4 30 40"
  "via 22222222-0000-4000-8000-000000000004 F.Cu GND 0.6 0.3 31 40 In1.Cu"
  "via 22222222-0000-4000-8000-000000000005 In1.Cu GND 0.6 0.3 32 40 In2.Cu"
  "zone 22222222-0000-4000-8000-000000000006 F.Cu GND 0.25 0 0 30 0 30 20 0 20 -5 10"
  "keepout 22222222-0000-4000-8000-000000000007 B.Cu - 0.25 0 0 30 0 30 20"
  "line 22222222-0000-4000-8000-000000000008 F.SilkS - 0.15 0 0 1 1"
  "rect 22222222-0000-4000-8000-000000000009 Edge.Cuts - 0.1 200 200 -10 -10"
  "circle 22222222-0000-4000-8000-00000000000a B.Mask - 0.15 0 0 1 1"
  "garc 22222222-0000-4000-8000-00000000000b Dwgs.User - 0.15 0 0 1 1 0 2"
  "poly 22222222-0000-4000-8000-00000000000c F.Cu - 0.15 -50 0 -51 1 -50 2 -54 3 -57 -8"
  "label 22222222-0000-4000-8000-00000000000d F.SilkS - 0.15 1 90 5 6 Hello \"big\" \\ wörld"
  "label 22222222-0000-4000-8000-00000000000e B.SilkS - 0.15 1.2 0 5 6 Back"
  "limit pad_to_mask_clearance 0.05"
  "limit solder_mask_min_width 0.1"
  "limit pad_to_paste_clearance -0.05")

cp_batch("${source}" set 76 ${unlock}
  "unlock ${prefix}09" "unlock ${prefix}0a" "unlock ${prefix}07"
  "unlock ${prefix}46"
  "text ${prefix}09 U77 \"q\"" "hide ${prefix}09" "show ${prefix}0b"
  "layer ${prefix}0a F.SilkS" "text ${prefix}07 hallo \\ x"
  "unlock ${prefix}0d" "layer ${prefix}0d In1.Cu" "width ${prefix}0d 0.7"
  "points ${prefix}0d 100 100 105 107"
  "net ${segment} VCC" "points ${segment} 301 2 303 4"
  "layer 11111111-aaaa-4aaa-8aaa-000000000002 B.Cu"
  "size ${prefix}75 0.9 0.45" "net ${prefix}78 -"
  "layer ${prefix}7c B.Cu" "net ${prefix}7c VCC"
  "points ${prefix}7e 0 0 10 0 10 11 0 11 -3 5"
  "text ${prefix}5a New" "layer ${prefix}5a F.Cu" "text ${prefix}58 New box")

# Footprints of the KiCad libraries replace small ones at each angle, on both
# sides of the board.
set(board "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")
(general (thickness 1.6)) (paper \"A4\") (layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal)
(9 \"F.Adhes\" user \"F.Adhesive\") (11 \"B.Adhes\" user \"B.Adhesive\") (13 \"F.Paste\" user) (15 \"B.Paste\" user)
(5 \"F.SilkS\" user) (7 \"B.SilkS\" user) (1 \"F.Mask\" user) (3 \"B.Mask\" user)
(31 \"F.CrtYd\" user) (29 \"B.CrtYd\" user) (35 \"F.Fab\" user) (33 \"B.Fab\" user)) (setup)\n")
set(edits)
set(index 10)
set(library "${REAL_KICAD_SHARE}/footprints")
foreach(name Resistor_SMD:R_0603_1608Metric Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal
    Package_SO:SOIC-8_3.9x4.9mm_P1.27mm LED_SMD:LED_0603_1608Metric
    Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical
    Package_DFN_QFN:QFN-16-1EP_3x3mm_P0.5mm_EP1.75x1.75mm
    RF_Module:ESP32-WROOM-32 Fuse:Fuse_1206_3216Metric)
  string(REPLACE ":" ".pretty/" file "${name}")
  if(NOT EXISTS "${library}/${file}.kicad_mod")
    message(FATAL_ERROR "The KiCad library has no ${name}")
  endif()
  foreach(angle 0 90 180 270)
    foreach(side top back)
      set(uuid "33333333-0000-4000-8000-0000000000${index}")
      math(EXPR x "${index} * 25")
      string(APPEND board "(footprint \"old:R\" (layer \"F.Cu\") (uuid \"${uuid}\") (at ${x} 50)
(property \"Reference\" \"R${index}\" (at 0 -2 0) (layer \"F.SilkS\") (uuid \"33333333-0001-4000-8000-0000000000${index}\")
 (effects (font (size 1 1) (thickness 0.15)) (justify left)))
(pad \"1\" smd rect (at -1 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"A${index}\"))
(pad \"2\" smd rect (at 1 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"B${index}\")))\n")
      list(APPEND edits "turnto ${uuid} ${angle}")
      if(side STREQUAL "back")
        list(APPEND edits "flip ${uuid}")
      endif()
      list(APPEND edits "replace ${uuid} ${library}/${file}.kicad_mod ${name}")
      math(EXPR index "${index} + 1")
    endforeach()
  endforeach()
endforeach()
file(WRITE "${base}/parts-source.kicad_pcb" "${board})\n")
cp_kicad_save("${base}/parts-source.kicad_pcb")
cp_batch("${base}/parts-source.kicad_pcb" parts 150 ${edits})
file(READ "${base}/parts.kicad_pcb" text)
foreach(net A10 B10 A73 B73)
  string(FIND "${text}" "(net \"${net}\")" place)
  if(place EQUAL -1)
    message(FATAL_ERROR "The replacement lost the net ${net}")
  endif()
endforeach()
message(STATUS "PASS installed_board_batch_real_kicad")
