# Compare the batches of board edits with the real KiCad. KiCad saves each result
# again, and every object must stay the same (acceptance criteria C4 and B7).
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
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

# Apply the edits. count is the least number of edits, so that an empty list
# cannot pass.
function(cp_apply board name count)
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
endfunction()

# Let KiCad save the result and compare it with the expected board.
function(cp_compare name expected)
  file(COPY_FILE "${base}/${name}.kicad_pcb" "${base}/${name}-kicad.kicad_pcb")
  cp_kicad_save("${base}/${name}-kicad.kicad_pcb")
  execute_process(COMMAND "${BATCH_EXE}" compare "${base}/${expected}.kicad_pcb"
      "${base}/${name}-kicad.kicad_pcb"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${result}" "0" "KiCad keeps every object of ${name} (${output}${error})")
  if(NOT output MATCHES "objects ([0-9]+) different 0" OR CMAKE_MATCH_1 LESS 5)
    message(FATAL_ERROR "The test ${name} compared no objects: ${output}")
  endif()
endfunction()

function(cp_batch board name count)
  cp_apply("${board}" "${name}" "${count}" ${ARGN})
  cp_compare("${name}" "${name}")
endfunction()

# The type and the UUID of each object of the board.
file(READ "${source}" text)
string(REPLACE ";" "<semicolon>" text "${text}")
string(REPLACE "[" "<open>" text "${text}")
string(REPLACE "]" "<close>" text "${text}")
string(REPLACE "\\" "<backslash>" text "${text}")
string(REPLACE "\n\t(" ";(" objects "${text}")
set(prefix "c0b0a1d0-0000-4000-8000-0000000000")
# A member can be unlocked only after its group.
set(unlock)
set(members)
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
  if(NOT type MATCHES "^(target|point|group|generated)$")
    list(APPEND members "unlock ${uuid}")
  elseif(NOT type MATCHES "^(target|point)$")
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

list(APPEND unlock ${members})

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
  "unlock ${prefix}46"
  "unlock ${prefix}09" "unlock ${prefix}0a" "unlock ${prefix}07"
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

# Each part of a footprint that KiCad can lock. The group ..46 has some of them.
set(locks "unlock ${prefix}08" "unlock ${prefix}46")
set(parts)
foreach(part 07 09 0a 0d 0e 0f 10 11 12 13 14 15 16 17 18 19 1a 1c 1f 20 29 2b 2d 2e 30
    3f 40 41 42 43 44 45)
  list(APPEND parts "unlock ${prefix}${part}")
endforeach()
cp_batch("${source}" part-unlock 34 ${locks} ${parts})
set(part_locks ${parts})
list(TRANSFORM part_locks REPLACE "^unlock" "lock")
cp_batch("${source}" part-lock 66 ${locks} ${parts} ${part_locks})

# The footprint 08 has a part of each type. It can turn without its image, table
# and dimensions.
set(rest ${locks} ${parts})
foreach(part 1f 1c 29 2b 2d 2e 30)
  list(APPEND rest "delete ${prefix}${part}")
endforeach()
cp_batch("${source}" whole-turn 42 ${rest} "rotate ${prefix}08 90 10 20")
cp_batch("${source}" whole-half 42 ${rest} "rotate ${prefix}08 180 10 20")

# KiCad writes the layers and the copper of a zone in the order of the layer
# numbers. That is not the order from the top to the bottom on 4 copper layers.
set(new "44444444-0000-4000-8000-0000000000")
set(shape "(polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))")
set(fill "(fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3))")
set(board "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")
(general (thickness 1.6)) (paper \"A4\") (layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)
(2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user) (7 \"B.SilkS\" user)
(17 \"Dwgs.User\" user)) (setup (pad_to_mask_clearance 0.1) (solder_mask_min_width 0.1) (pad_to_paste_clearance 0.1))
(footprint \"a:b\" (layer \"F.Cu\") (uuid \"${new}01\") (at 60 60) (attr smd)
(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"GND\") (uuid \"${new}02\"))
(zone (layers \"F.Cu\" \"In1.Cu\" \"In2.Cu\") (uuid \"${new}03\") (hatch edge 0.5) (connect_pads (clearance 0))
(min_thickness 0.25) (keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour allowed) (footprints allowed))
${fill} ${shape}))\n")
foreach(zone "10 F.Cu In1.Cu In2.Cu B.Cu" "11 F.Cu In1.Cu" "12 In1.Cu In2.Cu" "13 In2.Cu B.Cu")
  string(REPLACE " " ";" layers "${zone}")
  list(POP_FRONT layers number)
  list(JOIN layers "\" \"" names)
  string(APPEND board "(zone (net \"GND\") (layers \"${names}\") (uuid \"${new}${number}\") (hatch edge 0.5)\n")
  foreach(layer IN LISTS layers)
    string(APPEND board "(property (layer \"${layer}\") (hatch_position (xy 1 ${number})))\n")
  endforeach()
  string(APPEND board "(connect_pads (clearance 0.2)) (min_thickness 0.25) ${fill} ${shape}\n")
  set(at 0)
  foreach(layer IN LISTS layers)
    math(EXPR at "${at} + 1")
    string(APPEND board "(filled_polygon (layer \"${layer}\") (pts (xy ${at} 0) (xy 9 0) (xy 9 9)))\n")
  endforeach()
  string(APPEND board ")\n")
endforeach()
set(stroke "(stroke (width 0.1) (type solid))")
string(APPEND board "(gr_line (start 0 50) (end 5 50) ${stroke} (layer \"F.Cu\") (net \"GND\") (uuid \"${new}20\"))
(gr_rect (start 0 55) (end 9 60) (radius 1) ${stroke} (fill no) (layer \"F.SilkS\") (uuid \"${new}21\"))
(gr_arc (start 0 70) (mid 5 65) (end 10 70) ${stroke} (layer \"F.SilkS\") (uuid \"${new}22\"))
(gr_text \"a\" (at 0 80) (layer \"Dwgs.User\") (uuid \"${new}23\") (effects (font (size 1 1) (thickness 0.1))))
(gr_rect (start 20 55) (end 29 60) ${stroke} (fill yes) (layer \"F.SilkS\") (uuid \"${new}24\"))
(arc (start 0 90) (mid 5 85) (end 10 90) (width 0.2) (layer \"F.Cu\") (net \"GND\") (uuid \"${new}25\"))
(group \"inner\" (uuid \"${new}40\") (members \"${new}20\"))
(group \"outer\" (uuid \"${new}41\") (members \"${new}01\" \"${new}21\" \"${new}40\"))
(embedded_fonts no))\n")
file(WRITE "${base}/inner-source.kicad_pcb" "${board}")
cp_kicad_save("${base}/inner-source.kicad_pcb")
set(zones "zone ${new}30 F.Cu:B.Cu GND 0.25 0 0 30 0 30 20 0 20" "keepout ${new}31 F.Cu:In2.Cu - 0.25 0 0 30 0 30 20")
cp_batch("${base}/inner-source.kicad_pcb" inner-new 2 ${zones})
cp_batch("${base}/inner-source.kicad_pcb" inner-flip 8 ${zones} "flip ${new}01" "flip ${new}10 0 0"
  "flip ${new}11 0 0" "flip ${new}12 0 0" "flip ${new}13 0 0" "flip ${new}31 0 0")
cp_batch("${base}/inner-source.kicad_pcb" inner-set 13
  "layer ${new}20 F.SilkS" "points ${new}21 9 9 4 1" "points ${new}22 10 70 5 65 0 70"
  "layer ${new}23 F.SilkS" "width ${new}24 0" "points ${new}25 10 90 5 85 0 90"
  "layer ${new}10 In1.Cu" "net ${new}11 -" "limit pad_to_mask_clearance 0"
  "limit solder_mask_min_width 0" "limit pad_to_paste_clearance 0"
  "rotate ${new}21 30 0 0" "lock ${new}03")

# Arcs with a middle point near one end, below and above half a turn. KiCad would
# draw some of them on the other side. KiCad removes equal graphics, so each arc
# has its own width.
set(arcs)
set(width 10)
foreach(points "10 0 6 8 0 -10" "10 0 8.660254 5 0 -10" "10 0 9.396926 3.420201 -9.848078 1.736482"
    "0 -10 6 8 10 0" "10 0 0 10 0 -10" "10 0 -9.999962 0.027566 0 -10" "0 0 1 0.1 5 5"
    "10 0 9.999999 0.004 -10 0.001" "3 4 5 0 4 3")
  math(EXPR width "${width} + 1")
  list(APPEND arcs "garc - F.SilkS - 0.${width} ${points}" "points ${new}22 ${points}")
endforeach()
cp_batch("${base}/inner-source.kicad_pcb" arcs 18 ${arcs})

# When KiCad saves a locked group, it also locks the members and the groups in it.
# This is the only difference to the board of Copperline.
cp_apply("${base}/inner-source.kicad_pcb" group-lock 1 "lock ${new}41")
cp_apply("${base}/inner-source.kicad_pcb" member-lock 4 "lock ${new}41" "lock ${new}40"
  "lock ${new}20" "lock ${new}21")
cp_compare(group-lock member-lock)
cp_compare(member-lock member-lock)

# Text boxes of footprints at angles that KiCad writes with a start and an end,
# and at other angles. They turn around the footprint, and between the forms.
string(REGEX REPLACE "\n\\(footprint.*" "" board "${board}")
set(edits)
set(index 10)
foreach(angle 0 90 180 270)
  foreach(letters 0 90 180 270 45)
    math(EXPR x "${index} * 10")
    math(EXPR own "${letters} - ${angle}")
    set(uuid "55555555-0000-4000-8000-0000000000${index}")
    string(APPEND board "\n(footprint \"a:b\" (layer \"F.Cu\") (uuid \"${uuid}\") (at ${x} 60 ${angle}) (attr smd)
(fp_text_box \"box\" (pts (xy 0 0) (xy 4 0) (xy 4 2) (xy 0 2)) (margins 0.1 0.1 0.1 0.1) (angle ${own})
(layer \"F.SilkS\") (uuid \"66666666-0000-4000-8000-0000000000${index}\") (effects (font (size 1 1) (thickness 0.1)))
(border yes) ${stroke} (knockout no)))")
    math(EXPR way "${index} % 4")
    if(way EQUAL 0)
      list(APPEND edits "flip ${uuid}")
    elseif(way EQUAL 1)
      list(APPEND edits "rotate ${uuid} 180")
    elseif(way EQUAL 2)
      list(APPEND edits "rotate 66666666-0000-4000-8000-0000000000${index} 90 ${x} 60")
    else()
      list(APPEND edits "rotate ${uuid} 90" "flip ${uuid}")
    endif()
    math(EXPR index "${index} + 1")
  endforeach()
endforeach()
# Text boxes with outlines of the letters. A new width and a turn between two axes
# move the letters.
string(APPEND board "\n(footprint \"a:b\" (layer \"F.Cu\") (uuid \"${new}50\") (at 20 120) (attr smd)
(fp_text_box \"box\" (start 0 0) (end 5 3) (margins 0.5 0.5 0.5 0.5) (layer \"F.SilkS\") (uuid \"${new}51\")
(effects (font (face \"DejaVu Sans\") (size 1 1) (thickness 0.1)) (justify left top)) (border yes) ${stroke} (knockout no)))")
# KiCad does not exchange the margins of a box when it flips.
string(APPEND board "\n(footprint \"a:b\" (layer \"F.Cu\") (uuid \"${new}55\") (at 20 140) (attr smd)
(fp_text_box \"box\" (start 0 0) (end 5 3) (margins 0 0.5 2 0.5) (layer \"F.SilkS\") (uuid \"${new}56\")
(effects (font (face \"DejaVu Sans\") (size 1 1) (thickness 0.1)) (justify left top)) (border yes) ${stroke} (knockout no)))")
foreach(index 52 53 54)
  string(APPEND board "\n(gr_text_box \"box\" (start ${index} 120) (end 60 123) (margins 0.5 0.5 0.5 0.5) (layer \"F.SilkS\")
(uuid \"${new}${index}\") (effects (font (face \"DejaVu Sans\") (size 1 1) (thickness 0.1)) (justify left top)) (border yes) ${stroke} (knockout no))")
endforeach()
list(APPEND edits "width ${new}51 0.6" "rotate ${new}50 30" "width ${new}52 0.6" "rotate ${new}53 30 53 120"
  "rotate ${new}54 90 54 120" "flip ${new}55")
file(WRITE "${base}/boxes-source.kicad_pcb" "${board}\n(embedded_fonts no))\n")
cp_kicad_save("${base}/boxes-source.kicad_pcb")
cp_batch("${base}/boxes-source.kicad_pcb" boxes 26 ${edits})

# Footprints of the KiCad libraries replace small ones at each angle, on both
# sides of the board. Some have groups, zones, text boxes, shapes of a pad, or a
# list with an older name.
set(board "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")
(general (thickness 1.6)) (paper \"A4\") (layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal)
(9 \"F.Adhes\" user \"F.Adhesive\") (11 \"B.Adhes\" user \"B.Adhesive\") (13 \"F.Paste\" user) (15 \"B.Paste\" user)
(5 \"F.SilkS\" user) (7 \"B.SilkS\" user) (1 \"F.Mask\" user) (3 \"B.Mask\" user)
(31 \"F.CrtYd\" user) (29 \"B.CrtYd\" user) (35 \"F.Fab\" user) (33 \"B.Fab\" user)) (setup)\n")
set(edits)
set(index 100)
set(library "${REAL_KICAD_SHARE}/footprints")
set(others RF_Module:Raytac_MDBT42Q Connector_Coaxial:SMA_Amphenol_901-143_Horizontal
    Symbol:LayerMarker_4_6.35x2.54mm_TextH1mm_P1.27mm_Named_BottomMirrored
    Connector_Hirose:Hirose_DF57H-2P-1.2V_1x02_P1.2mm_Socket
    Mounting_Wuerth:Mounting_Wuerth_WA-SMSI-M1.6_H1mm_9774010633
    Package_DIP:DIP-24_18.0mmx34.29mm_W15.24mm Package_BGA:TFBGA-265_14x14mm_Layout17x17_P0.8mm
    Connector_Coaxial:LEMO-EPL.00.250.NTN)
foreach(name Resistor_SMD:R_0603_1608Metric Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal
    Package_SO:SOIC-8_3.9x4.9mm_P1.27mm LED_SMD:LED_0603_1608Metric
    Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical
    Package_DFN_QFN:QFN-16-1EP_3x3mm_P0.5mm_EP1.75x1.75mm
    Package_SON:Texas_S-PDSO-N12 RF_Module:ESP32-WROOM-32 Fuse:Fuse_1206_3216Metric
    ${others})
  string(REPLACE ":" ".pretty/" file "${name}")
  if(NOT EXISTS "${library}/${file}.kicad_mod")
    message(FATAL_ERROR "The KiCad library has no ${name}")
  endif()
  foreach(angle 0 90 180 270)
    foreach(side top back)
      set(uuid "33333333-0000-4000-8000-000000000${index}")
      math(EXPR x "(${index} - 100) * 14 + 20")
      string(APPEND board "(footprint \"old:R\" (layer \"F.Cu\") (uuid \"${uuid}\") (at ${x} 50)
(property \"Reference\" \"R${index}\" (at 0 -2 0) (layer \"F.SilkS\") (uuid \"33333333-0001-4000-8000-000000000${index}\")
 (effects (font (size 1 1) (thickness 0.15)) (justify left)))")
      # A replacement keeps all nets, and some of the others have no pads.
      if(NOT name IN_LIST others)
        string(APPEND board "(pad \"1\" smd rect (at -1 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"A${index}\"))
(pad \"2\" smd rect (at 1 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"B${index}\"))")
      endif()
      string(APPEND board ")\n")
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
cp_batch("${base}/parts-source.kicad_pcb" parts 255 ${edits})
file(READ "${base}/parts.kicad_pcb" text)
foreach(net A100 B100 A163 B163)
  string(FIND "${text}" "(net \"${net}\")" place)
  if(place EQUAL -1)
    message(FATAL_ERROR "The replacement lost the net ${net}")
  endif()
endforeach()
# A library with each other kind of object. KiCad writes the file first, so it has
# each list of KiCad: 31 layers of the custom pad stack, and no margins of the bar
# code. The board has 2 copper layers.
set(letters "(effects (font (size 1 1) (thickness 0.15)))")
set(cell "(margins 0.1 0.1 0.1 0.1) (span 1 1) (layer \"F.SilkS\") ${letters}")
set(format "(format (prefix \"\") (suffix \"\") (units 3) (units_format 0) (precision 4) (suppress_zeroes yes))")
set(style "(style (thickness 0.1) (arrow_length 1.27) (text_position_mode 0)")
file(MAKE_DIRECTORY "${base}/forms.pretty")
set(contacts "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\"))
(pad \"2\" smd rect (at 3 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\"))")
set(library "(footprint \"forms\" (version 20260206) (generator \"pcbnew\")
(generator_version \"10.0\") (layer \"F.Cu\") (attr smd) (duplicate_pad_numbers_are_jumpers no)
(fp_line (start 0 0) (end 5 0) ${stroke} (layer \"F.SilkS\"))")
set(shapes "(table (column_count 2) (layer \"F.SilkS\") (border (external yes) (header yes) ${stroke})
(separators (rows yes) (cols yes) ${stroke}) (column_widths 5 5) (row_heights 3)
(cells (table_cell \"a\" (start 0 0) (end 5 3) ${cell}) (table_cell \"b\" (start 5 0) (end 10 3) ${cell})))
(dimension (type aligned) (layer \"F.Fab\") (pts (xy 0 0) (xy 10 0)) (height 2) ${format}
${style} (arrow_direction outward) (extension_height 0.58642) (extension_offset 0) (keep_text_aligned yes))
(gr_text \"10\" (at 5 1 0) (layer \"F.Fab\") ${letters}))
(dimension (type orthogonal) (layer \"F.Fab\") (pts (xy 0 0) (xy 10 5)) (height 2) (orientation 0) ${format}
${style} (arrow_direction outward) (extension_height 0.58642) (extension_offset 0) (keep_text_aligned yes))
(gr_text \"10\" (at 5 1 0) (layer \"F.Fab\") ${letters}))
(dimension (type leader) (layer \"F.Fab\") (pts (xy 0 0) (xy 10 5)) (format (prefix \"\") (suffix \"\") (units 0)
(units_format 0) (precision 4) (override_value \"A\")) ${style} (text_frame 1) (extension_offset 0))
(gr_text \"A\" (at 12 5 0) (layer \"F.Fab\") ${letters}))
(dimension (type center) (layer \"F.Fab\") (pts (xy 0 0) (xy 3 0)) ${style} (extension_offset 0)))
(dimension (type radial) (layer \"F.Fab\") (pts (xy 0 0) (xy 3 0)) (leader_length 4) ${format}
${style} (extension_offset 0) (keep_text_aligned yes)) (gr_text \"R 3\" (at 9 1 0) (layer \"F.Fab\") ${letters}))")
set(code "(barcode (at 9 9 0) (layer \"F.SilkS\") (size 5 5) (text \"abc\") (text_height 1) (type qr) (ecc_level L) (hide no) (knockout no))")
set(oval "(point (at 1 2) (size 1) (layer \"F.Fab\"))
${contacts}
(pad \"3\" thru_hole circle (at 0 5) (size 2 2) (drill oval 0.8 0.8) (layers \"*.Cu\" \"*.Mask\") (remove_unused_layers no))")
set(stack "(pad \"4\" thru_hole circle (at 5 5) (size 2 2) (drill 0.8) (layers \"*.Cu\" \"*.Mask\") (remove_unused_layers no)
(padstack (mode custom) (layer \"In1.Cu\" (shape rect) (size 1.5 1.5)) (layer \"B.Cu\" (shape rect) (size 1.8 1.8))))")
set(copper "(zone (layers \"F.Cu\" \"In5.Cu\") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25) ${fill} ${shape}
(filled_polygon (layer \"F.Cu\") (pts (xy 0 0) (xy 9 0) (xy 9 9))) (filled_polygon (layer \"In5.Cu\") (pts (xy 0 0) (xy 9 0) (xy 9 9))))")
file(WRITE "${base}/forms.pretty/shapes.kicad_mod"
  "${library}\n${shapes}\n${code}\n${oval}\n${stack}\n${copper}\n(embedded_fonts no))\n")
file(WRITE "${base}/forms.pretty/pads.kicad_mod" "${library}\n${code}\n${oval}\n${stack}\n${copper}\n(embedded_fonts no))\n")
file(WRITE "${base}/forms.pretty/sides.kicad_mod" "${library}\n${oval}\n${copper}\n(embedded_fonts no))\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "HOME=${base}/home" "XDG_CONFIG_HOME=${base}/home"
    "KICAD_CONFIG_HOME=${base}/home" "TMPDIR=${base}/home" "LC_ALL=C"
    "${REAL_KICAD_CLI}" fp upgrade --force "${base}/forms.pretty"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
cp_assert_eq("${result}" "0" "KiCad saves the library (${output}${error})")
file(READ "${base}/forms.pretty/shapes.kicad_mod" text)
foreach(list "layer \"In30.Cu\"" "filled_polygon" "drill oval 0.8" "type radial" "table_cell" "barcode")
  string(FIND "${text}" "(${list}" place)
  if(place EQUAL -1)
    message(FATAL_ERROR "The library of KiCad has no ${list}")
  endif()
endforeach()
set(uuid "33333333-0000-4000-8000-000000000")
cp_batch("${base}/parts-source.kicad_pcb" forms 6
  "replace ${uuid}100 ${base}/forms.pretty/shapes.kicad_mod test:shapes" "move ${uuid}100 1 2"
  "replace ${uuid}108 ${base}/forms.pretty/pads.kicad_mod test:pads"
  "rotate ${uuid}108 90" "flip ${uuid}116"
  "replace ${uuid}116 ${base}/forms.pretty/sides.kicad_mod test:sides")

# Pads whose layers KiCad writes in another way on a board, on both sides. The pad 2
# is only on a layer that the board does not have. The text box has no line.
set(pads)
set(number 0)
foreach(pad "thru_hole|F.Cu\" \"B.Cu\" \"In1.Cu\" \"In2.Cu" "thru_hole|In5.Cu\" \"F.Mask" "smd|In5.Cu"
    "smd|User.9\" \"F.Paste\" \"F.Cu" "np_thru_hole|F.Cu\" \"In14.Cu\" \"F.CrtYd" "smd|B.Cu\" \"In3.Cu\" \"F.Cu\" \"F.Mask"
    "connect|In14.Cu\" \"F.CrtYd" "thru_hole|*.Mask")
  string(REGEX MATCH "^[a-z_]+" kind "${pad}")
  string(REGEX REPLACE "^[a-z_]+\\|" "" layers "${pad}")
  math(EXPR number "${number} + 1")
  set(drill "")
  if(kind MATCHES "hole")
    set(drill "(drill 0.5)")
  endif()
  set(unused "")
  if(kind STREQUAL "thru_hole")
    set(unused "(remove_unused_layers no)")
  endif()
  string(APPEND pads "(pad \"${number}\" ${kind} circle (at 0 ${number}) (size 1 1) ${drill} (layers \"${layers}\") ${unused})\n")
endforeach()
file(WRITE "${base}/forms.pretty/layers.kicad_mod" "${library}
(fp_text_box \"box\" (start 0 0) (end 5 3) (margins 1 1 1 1) (layer \"F.SilkS\") ${letters}
(border yes) (stroke (width -0.000001) (type solid)) (knockout no))
${pads}(embedded_fonts no))\n")
cp_batch("${base}/parts-source.kicad_pcb" layers 5
  "replace ${uuid}100 ${base}/forms.pretty/layers.kicad_mod test:layers" "flip ${uuid}116" "rotate ${uuid}116 90"
  "replace ${uuid}116 ${base}/forms.pretty/layers.kicad_mod test:layers" "flip ${uuid}100")

# KiCad gives a via the net of the track that it touches. This is the only
# difference to the board of Copperline.
cp_apply("${base}/inner-source.kicad_pcb" via-net 2 "segment ${new}60 F.Cu GND 0.25 20 100 40 100"
  "via ${new}61 - - 0.6 0.3 30 100")
cp_apply("${base}/inner-source.kicad_pcb" via-net-kicad 2 "segment ${new}60 F.Cu GND 0.25 20 100 40 100"
  "via ${new}61 - GND 0.6 0.3 30 100")
cp_compare(via-net via-net-kicad)

# KiCad moves the data of a file in a footprint to the end of the board. The
# footprint and the list with the files of the board are the only differences.
set(data "|KLUv/SAJSQAAZGF0YXNoZWV0|")
file(WRITE "${base}/forms.pretty/file.kicad_mod" "${library}\n${contacts}\n(embedded_fonts no) (embedded_files
(file (name \"datasheet.bin\") (type datasheet) (data ${data}) (checksum \"6DB6475A99F75E2BD7FEC4F491636229\"))))\n")
cp_apply("${base}/parts-source.kicad_pcb" file 1 "replace ${uuid}116 ${base}/forms.pretty/file.kicad_mod test:file")
file(COPY_FILE "${base}/file.kicad_pcb" "${base}/file-kicad.kicad_pcb")
cp_kicad_save("${base}/file-kicad.kicad_pcb")
execute_process(COMMAND "${BATCH_EXE}" compare "${base}/file.kicad_pcb" "${base}/file-kicad.kicad_pcb"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
if(NOT output MATCHES "objects [0-9]+ different 3\n")
  message(FATAL_ERROR "KiCad changed another object: ${output}${error}")
endif()
file(READ "${base}/file-kicad.kicad_pcb" text)
string(FIND "${text}" "\n\t(embedded_files" place)
string(FIND "${text}" "${data}" first)
string(FIND "${text}" "${data}" last REVERSE)
if(place EQUAL -1 OR first LESS place OR NOT first EQUAL last)
  message(FATAL_ERROR "The board of KiCad does not have the data of the file one time")
endif()

# A part of a footprint that has an angle between two axes. KiCad calculates its
# relative coordinates again, and they can differ by 1 nm.
function(cp_line_nm path result)
  file(READ "${path}" text)
  if(NOT text MATCHES "\\(fp_line[^(]*\\(start ([-0-9.]+) ([-0-9.]+)\\)[^(]*\\(end ([-0-9.]+) ([-0-9.]+)\\)")
    message(FATAL_ERROR "No line is in ${path}")
  endif()
  set(all)
  foreach(value "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}" "${CMAKE_MATCH_3}" "${CMAKE_MATCH_4}")
    if(NOT value MATCHES "^(-?)([0-9]+)(\\.([0-9]+))?$")
      message(FATAL_ERROR "The coordinate ${value} is not a number")
    endif()
    set(sign "${CMAKE_MATCH_1}")
    set(whole "${CMAKE_MATCH_2}")
    string(SUBSTRING "${CMAKE_MATCH_4}000000" 0 6 part)
    math(EXPR nm "${sign}(${whole} * 1000000 + 1${part} - 1000000)")
    list(APPEND all "${nm}")
  endforeach()
  set(${result} "${all}" PARENT_SCOPE)
endfunction()
string(REGEX REPLACE "\n\\(footprint.*" "" board "${board}")
string(APPEND board "\n(footprint \"a:b\" (layer \"F.Cu\") (uuid \"${new}70\") (at 20 20 33) (attr smd)
(fp_line (start 0.1 0.2) (end 5.3 1.7) ${stroke} (layer \"F.SilkS\") (uuid \"${new}71\")))\n(embedded_fonts no))\n")
file(WRITE "${base}/turned-source.kicad_pcb" "${board}")
cp_kicad_save("${base}/turned-source.kicad_pcb")
cp_line_nm("${base}/turned-source.kicad_pcb" before)
foreach(step 1 2 3 4 5 6 7 8 9)
  cp_apply("${base}/turned-source.kicad_pcb" turned 1 "move ${new}71 1.23456${step} ${step}.7")
  cp_line_nm("${base}/turned.kicad_pcb" ours)
  cp_kicad_save("${base}/turned.kicad_pcb")
  cp_line_nm("${base}/turned.kicad_pcb" theirs)
  if(ours STREQUAL before)
    message(FATAL_ERROR "The line did not move")
  endif()
  foreach(mine other IN ZIP_LISTS ours theirs)
    math(EXPR difference "${mine} - ${other}")
    if(difference GREATER 1 OR difference LESS -1)
      message(FATAL_ERROR "KiCad moved the line by ${difference} nm")
    endif()
  endforeach()
endforeach()
message(STATUS "PASS installed_board_batch_real_kicad")
