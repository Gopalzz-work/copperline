# F1 and L10: a package check finds a missing, exchanged, old or changed file.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-package")
set(p "${base}/package")

# The unchanged export has no failure. The proof of KiCad and the tolerance that
# the fabricator does not publish stay open, so the package is not complete.
cp_fab_package("${p}")
file(COPY "${fab_fixture}/mini/copperline-package.json" DESTINATION "${p}")
cp_snapshot("${p}" before)
cp_fab_check(3 "good package" "${p}" --board "${fab_board}")
cp_json_assert_eq("${report}" "copperline.fab-check.v1" "schema" "schema")
cp_json_assert_on("${report}" "good package" "ok")
cp_json_assert_off("${report}" "good package" "complete")
cp_json_assert_eq("${report}" "0" "good package" "failures_total")
foreach(check files record layers export drill connections copper outline placement bom board_length
    board_width board_thickness track_width clearance hole_size npth_hole_size slot_width
    via_diameter annular_width via_annular_width hole_to_hole via_hole_to_hole hole_clearance
    via_hole_clearance npth_hole_clearance inner_hole_clearance inner_via_hole_clearance
    edge_clearance silk_line_width silk_clearance plated_hole_tolerance)
  cp_fab_expect_state("${report}" "${check}" "pass" "good package")
endforeach()
cp_fab_expect_state("${report}" "npth_slot_width" "not_applicable" "good package")
cp_fab_expect_reason("${report}" "kicad_proof" "no_kicad_proof" "" "good package")
cp_fab_expect_reason("${report}" "rotation" "unknown_rotation" "" "good package")
cp_fab_expect_reason("${report}" "test_access" "missing_input" "--access" "good package")
cp_fab_expect_reason("${report}" "npth_hole_tolerance" "missing_limit" "" "good package")
cp_snapshot("${p}" after)
cp_assert_eq("${after}" "${before}" "the check does not change the package")

# Without the record and the board, the rest is still examined.
cp_fab_package("${p}")
cp_fab_check(3 "no record" "${p}")
cp_json_assert_on("${report}" "no record" "ok")
cp_fab_expect_reason("${report}" "record" "missing_input" "copperline-package.json" "no record")
cp_fab_expect_state("${report}" "copper" "not_checked" "no board")
cp_fab_expect_state("${report}" "placement" "not_checked" "no board")

# F1: remove each file.
set(fab_names)
file(GLOB files RELATIVE "${p}" "${p}/*")
list(LENGTH files count)
cp_assert_eq("${count}" "20" "number of files")
foreach(name IN LISTS files)
  cp_fab_package("${p}")
  file(REMOVE "${p}/${name}")
  file(COPY "${fab_fixture}/mini/copperline-package.json" DESTINATION "${p}")
  cp_fab_check(3 "without ${name}" "${p}" --board "${fab_board}")
  cp_json_assert_off("${report}" "without ${name}" "ok")
  cp_fab_expect_failure("${report}" "files" "missing_file" "${name}" "" "without ${name}")
  # The other files also show that this file is missing.
  cp_fab_package("${p}")
  file(REMOVE "${p}/${name}")
  cp_fab_check(3 "without ${name} and record" "${p}" --board "${fab_board}")
  cp_json_assert_off("${report}" "without ${name} and record" "ok")
endforeach()

# L10: the report names the file that is missing.
cp_fab_package("${p}")
file(REMOVE "${p}/fab-mini-pos.csv")
cp_fab_check(3 "no placement file" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "files" "missing_file" "placement" "" "no placement file")
cp_fab_expect_reason("${report}" "placement" "blocked_by_file" "placement" "no placement file")

cp_fab_package("${p}")
file(REMOVE "${p}/fab-mini-PTH.drl")
cp_fab_check(3 "no drill file" "${p}")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "" "no drill file")
# Without the plated holes, all nets with two layers would be open.
cp_fab_expect_state("${report}" "connections" "not_checked" "no drill file")
cp_fab_expect_reason("${report}" "connections" "blocked_by_file" "drill" "no drill file")

# F1: exchange two layers. The contents say what the layers are, so the names of
# the files are not enough to hide it.
cp_fab_package("${p}")
file(RENAME "${p}/fab-mini-In1_Cu.g1" "${p}/x")
file(RENAME "${p}/fab-mini-In2_Cu.g2" "${p}/fab-mini-In1_Cu.g1")
file(RENAME "${p}/x" "${p}/fab-mini-In2_Cu.g2")
cp_fab_check(3 "exchanged names" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "layers" "job_mismatch" "fab-mini-In1_Cu.g1" "" "exchanged names")
cp_fab_expect_failure("${report}" "layers" "job_mismatch" "fab-mini-In2_Cu.g2" "" "exchanged names")
foreach(pair "In1_Cu.g1;In2_Cu.g2;Copper,L2,Inr;Copper,L3,Inr"
    "F_Cu.gtl;B_Cu.gbl;Copper,L1,Top;Copper,L4,Bot")
  cp_fab_package("${p}")
  list(GET pair 0 left)
  list(GET pair 1 right)
  list(GET pair 2 left_function)
  list(GET pair 3 right_function)
  cp_fab_change("${p}/fab-mini-${left}" "${left_function}" "${right_function}")
  cp_fab_change("${p}/fab-mini-${right}" "${right_function}" "${left_function}")
  file(RENAME "${p}/fab-mini-${left}" "${p}/x")
  file(RENAME "${p}/fab-mini-${right}" "${p}/fab-mini-${left}")
  file(RENAME "${p}/x" "${p}/fab-mini-${right}")
  cp_fab_check(3 "exchanged content of ${left}" "${p}" --board "${fab_board}")
  cp_json_assert_off("${report}" "exchanged content of ${left}" "ok")
  cp_fab_expect_state("${report}" "copper" "fail" "exchanged content of ${left}")
endforeach()
# The outer layers have the pads of the netlist, so this needs no board.
cp_fab_check(3 "exchanged outer layers" "${p}")
cp_fab_expect_failure("${report}" "connections" "point_without_copper" "" "" "exchanged outer layers")

# F1: turn the diode in the placement file.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-pos.csv" "20.000000,-8.000000,90.000000" "20.000000,-8.000000,270.000000")
cp_fab_check(3 "reversed diode" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "placement" "part_rotation" "D1" "" "reversed diode")
foreach(change "D1-1;20.000000,-8.000000;20.100000,-8.000000;part_position;D1"
    "C1;180.000000,bottom;180.000000,top;part_side;C1"
    "R1;\"R1\";\"R9\";part_missing;R1"
    "R9;\"R1\";\"R9\";part_extra;R9")
  cp_fab_package("${p}")
  list(GET change 1 old)
  list(GET change 2 new)
  list(GET change 3 code)
  list(GET change 4 part)
  cp_fab_change("${p}/fab-mini-pos.csv" "${old}" "${new}")
  cp_fab_check(3 "placement ${code}" "${p}" --board "${fab_board}")
  cp_fab_expect_failure("${report}" "placement" "${code}" "${part}" "" "placement ${code}")
endforeach()

# L10: a file of an older export.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-B_Mask.gbs" "%TF.ProjectId,fab-mini," "%TF.ProjectId,fab-old,")
cp_fab_check(3 "old file" "${p}")
cp_fab_expect_failure("${report}" "export" "other_export" "fab-mini-B_Mask.gbs" "" "old file")
cp_fab_package("${p}")
file(COPY_FILE "${p}/fab-mini-F_Cu.gtl" "${p}/old-F_Cu.gtl")
cp_fab_check(3 "second copper file" "${p}")
cp_fab_expect_failure("${report}" "files" "duplicate_file" "" "" "second copper file")
cp_fab_package("${p}")
file(COPY "${fab_fixture}/mini/copperline-package.json" DESTINATION "${p}")
cp_fab_change("${p}/fab-mini-F_Silkscreen.gto" "D10*" "D10*\nG04 changed*")
file(WRITE "${p}/notes.txt" "not in the record\n")
cp_fab_check(3 "changed after the record" "${p}")
cp_fab_expect_failure("${report}" "record" "hash_mismatch" "fab-mini-F_Silkscreen.gto" "" "changed file")
cp_fab_expect_failure("${report}" "record" "not_in_record" "notes.txt" "" "added file")

# Only the record says if a second drawing or picture is an old one.
foreach(name assembly.pdf top.png)
  cp_fab_package("${p}")
  file(COPY_FILE "${p}/fab-mini-${name}" "${p}/old-${name}")
  cp_fab_check(3 "two of ${name}" "${p}" --board "${fab_board}")
  cp_json_assert_on("${report}" "two of ${name}" "ok")
  cp_fab_expect_reason("${report}" "files" "duplicate_file" "old-${name}" "two of ${name}")
  file(COPY "${fab_fixture}/mini/copperline-package.json" DESTINATION "${p}")
  cp_fab_check(3 "record without ${name}" "${p}" --board "${fab_board}")
  cp_fab_expect_state("${report}" "files" "pass" "record without ${name}")
  cp_fab_expect_failure("${report}" "record" "not_in_record" "old-${name}" "" "record without ${name}")
endforeach()

# F2: a picture of the same board can have other pixels. Each other difference
# is a failure.
cp_fab_package("${p}")
file(APPEND "${p}/fab-mini-top.png" "other pixels")
cp_fab_run(0 "other picture" check same-package "${p}" "${fab_fixture}/mini")
cp_json_assert_eq("${report}" "fab-mini-top.png" "other picture" "not_compared" 0 "file")
cp_json_assert_eq("${report}" "19" "other picture" "compared")
foreach(name fab-mini.step fab-mini-assembly.pdf fab-mini-pos.csv)
  file(APPEND "${p}/${name}" "other content")
  cp_fab_run(3 "other ${name}" check same-package "${p}" "${fab_fixture}/mini")
  cp_fab_expect_text("${report}" "\"file\":\"${name}\",\"code\":\"content_differs\"" "other ${name}")
endforeach()
file(REMOVE "${p}/fab-mini-top.png")
cp_fab_run(3 "no picture" check same-package "${p}" "${fab_fixture}/mini")
cp_fab_expect_text("${report}" "\"file\":\"fab-mini-top.png\",\"code\":\"unexpected_file\"" "no picture")
cp_make_empty("${base}/left")
cp_make_empty("${base}/right")
file(COPY_FILE "${fab_fixture}/mini/fab-mini-top.png" "${base}/left/top.png")
file(COPY_FILE "${fab_fixture}/mini/fab-mini-top.png" "${base}/right/top.png")
file(APPEND "${base}/right/top.png" "other pixels")
cp_fab_run(3 "only a picture" check same-package "${base}/left" "${base}/right")

# Long names. KiCad writes only the last 58 characters of a net in the netlist,
# so two nets can have equal names there.
set(tail "/Regulator/VERY_LONG_NAME_OF_A_NET_IN_A_SHEET_OF_A_SHEET_1")
string(REPEAT "value" 40 value)
cp_fab_package("${p}")
file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
cp_fab_change("${base}/changed.kicad_pcb" "\"SIG\"" "\"/Channel 1${tail}\"")
cp_fab_change("${base}/changed.kicad_pcb" "\"LED_A\"" "\"/Channel 2${tail}\"")
cp_fab_change("${base}/changed.kicad_pcb" "\"RED\"" "\"${value}\"")
cp_fab_change("${p}/fab-mini-pos.csv" "\"RED\"" "\"${value}\"")
cp_fab_change("${p}/fab-mini-bom.csv" "\"RED\"" "\"${value}\"")
file(GLOB files "${p}/*Cu.g*")
foreach(path IN LISTS files)
  file(READ "${path}" text)
  string(REPLACE "TO.N,SIG*" "TO.N,/Channel 1${tail}*" text "${text}")
  string(REPLACE "TO.N,LED_A*" "TO.N,/Channel 2${tail}*" text "${text}")
  file(WRITE "${path}" "${text}")
endforeach()
string(REPEAT "LONG" 45 reference)
set(reference "R1${reference}")
cp_fab_change("${base}/changed.kicad_pcb" "\"R1\"" "\"${reference}\"")
cp_fab_change("${p}/fab-mini-pos.csv" "\"R1\"" "\"${reference}\"")
cp_fab_change("${p}/fab-mini-bom.csv" "\"R1\"" "\"${reference}\"")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "TO.P,R1," "TO.P,${reference},")
cp_fab_change("${p}/fab-mini.d356" " R1    " " R1LONG")
cp_fab_change("${p}/fab-mini.d356" "7SIG  " "7M0000")
cp_fab_change("${p}/fab-mini.d356" "7LED_A" "7M0001")
cp_fab_change("${p}/fab-mini.d356" "P  UNITS" "P  NNAMEM0000 ${tail}\nP  NNAMEM0001 ${tail}\nP  UNITS")
cp_fab_check(3 "long names" "${p}" --board "${base}/changed.kicad_pcb")
foreach(check connections copper drill placement bom)
  cp_fab_expect_state("${report}" "${check}" "pass" "long names")
endforeach()
cp_fab_change("${p}/fab-mini-pos.csv" "${value}" "${value}x")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "/Channel 1${tail}" "/Channel 1${tail}x")
cp_fab_check(3 "changed long names" "${p}" --board "${base}/changed.kicad_pcb")
cp_fab_expect_failure("${report}" "placement" "part_value" "D1" "" "changed long names")
cp_fab_expect_failure("${report}" "connections" "net_differs" "" "" "changed long names")

# The record is for another revision of the board.
cp_fab_package("${p}")
file(COPY "${fab_fixture}/mini/copperline-package.json" DESTINATION "${p}")
file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
cp_fab_change("${base}/changed.kicad_pcb" "\"FAB TEST A\"" "\"FAB TEST B\"")
cp_fab_check(3 "changed board" "${p}" --board "${base}/changed.kicad_pcb")
cp_fab_expect_failure("${report}" "record" "board_changed" "" "" "changed board")

# L10: KiCad fills a zone again during the export and the copper changes. The
# same finding shows a teardrop, because a teardrop is a filled zone too.
cp_fab_package("${p}")
file(READ "${fab_board}" text)
string(REGEX REPLACE "(\\(filled_polygon[^x]*\\(pts[ \t\r\n]*\\(xy )([-0-9.]+)" "\\19.123" changed "${text}")
if("${changed}" STREQUAL "${text}")
  message(FATAL_ERROR "The board has no filled zone")
endif()
file(WRITE "${base}/refill.kicad_pcb" "${changed}")
cp_fab_check(3 "changed fill" "${p}" --board "${base}/refill.kicad_pcb")
cp_fab_expect_failure("${report}" "copper" "fill_differs" "" "" "changed fill")

# Another outline: a line that is only on the board or only in the file, and a
# corner with another radius.
foreach(change
    "outline_missing;(start 1 0);(start 1 0.5)"
    "outline_extra;(end 29 0);(end 20 0)"
    "outline_missing;(mid 0.292893 0.292893);(mid 0.3 0.3)")
  list(GET change 0 code)
  list(GET change 1 old)
  list(GET change 2 new)
  file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
  cp_fab_change("${base}/changed.kicad_pcb" "${old}" "${new}")
  cp_fab_check(3 "outline ${new}" "${p}" --board "${base}/changed.kicad_pcb")
  cp_fab_expect_failure("${report}" "outline" "${code}" "" "fab-mini-Edge_Cuts.gm1" "outline ${new}")
endforeach()

# A changed track, via, pad or hole on the board.
foreach(change
    "track_missing;(start 12.8 8);(start 12.9 8)"
    "via_differs;(size 0.8);(size 0.9)"
    "pad_differs;(size 1.5 1.5);(size 1.4 1.4)"
    "copper_extra;(at 20 11);(at 20.2 11)")
  list(GET change 0 code)
  list(GET change 1 old)
  list(GET change 2 new)
  file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
  cp_fab_change("${base}/changed.kicad_pcb" "${old}" "${new}")
  cp_fab_check(3 "${code}" "${p}" --board "${base}/changed.kicad_pcb")
  cp_fab_expect_failure("${report}" "copper" "${code}" "" "" "changed board")
endforeach()

# Two vias at one place need two holes.
file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
file(READ "${fab_board}" text)
string(REGEX MATCH "\n\t\\(via\n[^\n]*\\(at 20 11\\)\n.*" via "${text}")
string(FIND "${via}" "\n\t)" end)
if(end LESS 0)
  message(FATAL_ERROR "The board has no via at 20 11")
endif()
math(EXPR end "${end}+3")
string(SUBSTRING "${via}" 0 ${end} via)
cp_fab_change("${base}/changed.kicad_pcb" "${via}" "${via}${via}")
cp_fab_check(3 "two equal vias" "${p}" --board "${base}/changed.kicad_pcb")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "GND" "board" "two equal vias")

# The netlist and the drill files agree, but the holes of the board are others.
foreach(change
    "GND;(at 20 11);(at 20.2 11)"
    "GND;(drill 0.4);(drill 0.3)"
    "hole of J1-1;(drill 1);(drill 1.1)"
    "hole of J2-1;(drill oval 1 2);(drill oval 2 1)"
    "hole of H1-;(drill 2.2);(drill 2.3)")
  list(GET change 0 object)
  list(GET change 1 old)
  list(GET change 2 new)
  file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
  cp_fab_change("${base}/changed.kicad_pcb" "${old}" "${new}")
  cp_fab_check(3 "${new}" "${p}" --board "${base}/changed.kicad_pcb")
  cp_fab_expect_failure("${report}" "drill" "hole_missing" "${object}" "board" "${new}")
  cp_fab_expect_failure("${report}" "drill" "hole_extra" "" "board" "${new}")
endforeach()

# The copper and the netlist disagree: remove a track, then add one.
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "X5730000Y-8000000D02*\nX11200000Y-8000000D01*\n" "")
cp_fab_check(3 "removed track" "${p}")
cp_fab_expect_failure("${report}" "connections" "open_net" "VCC" "" "removed track")
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "X11200000Y-8000000D01*\n" "X11200000Y-8000000D01*\nX12800000Y-8000000D01*\n")
cp_fab_check(3 "added track" "${p}")
cp_fab_expect_state("${report}" "connections" "fail" "added track")
cp_fab_expect_failure("${report}" "connections" "short_circuit" "" "" "added track")

# Holes: a drill file with a hole more and one with a moved hole.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-PTH.drl" "X20.0Y-11.0\n" "X20.0Y-11.0\nX21.0Y-3.0\n")
cp_fab_check(3 "added hole" "${p}")
cp_fab_expect_failure("${report}" "drill" "hole_extra" "" "" "added hole")

# The BOM: a missing part, another part, an empty field, another footprint.
foreach(change
    "bom_part_missing;\"R1\",\"330\",\"fab:R_0603\",\"1\",\"\",\"C23138\"\n;;R1"
    "bom_part_extra;\"R1\",\"330\";\"R1,R7\",\"330\";R7"
    "bom_field_empty;\"C84256\";\"\";D1"
    "bom_footprint;\"fab:LED_0805\";\"fab:LED_0603\";D1")
  cp_fab_package("${p}")
  list(GET change 0 code)
  list(GET change 1 old)
  list(GET change 2 new)
  list(GET change 3 part)
  cp_fab_change("${p}/fab-mini-bom.csv" "${old}" "${new}")
  cp_fab_check(3 "${code}" "${p}" --board "${fab_board}")
  cp_fab_expect_failure("${report}" "bom" "${code}" "${part}" "" "${code}")
endforeach()

# A file that cannot be read is never a pass.
foreach(change "F_Cu.gtl;%MOMM*%;%MOXX*%" "PTH.drl;METRIC;FURLONG" "job.gbrjob;{;["
    "pos.csv;,bottom;,bottomX" "pos.csv;,bottom;,bo" "pos.csv;180.000000,bottom;180.000000"
    "pos.csv;180.000000,bottom;180.000000,bottom,top"
    "pos.csv;Ref,Val;Val,Val" "bom.csv;\"Refs\";\"Refs")
  cp_fab_package("${p}")
  list(GET change 0 name)
  list(GET change 1 old)
  list(GET change 2 new)
  cp_fab_change("${p}/fab-mini-${name}" "${old}" "${new}")
  cp_fab_check(3 "unreadable ${name}" "${p}" --board "${fab_board}")
  cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-mini-${name}" "" "unreadable ${name}")
endforeach()

# KiCad can write a slot as a route, and one file for all holes.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-PTH.drl" "X24.0Y-13.5G85X24.0Y-14.5" "G00X24.0Y-13.5\nM15\nG01X24.0Y-14.5\nM16")
cp_fab_check(3 "slot as a route" "${p}" --board "${fab_board}")
cp_fab_expect_state("${report}" "drill" "pass" "slot as a route")
cp_fab_expect_state("${report}" "files" "pass" "slot as a route")
cp_fab_change("${p}/fab-mini-PTH.drl" "G01X24.0Y-14.5" "G01X24.0Y-14.3")
cp_fab_check(3 "shorter route" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "" "shorter route")
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-PTH.drl" "Plated,1,4,PTH" "MixedPlating,1,4")
cp_fab_check(3 "one drill file" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-mini-PTH.drl" "" "one drill file")
cp_fab_expect_text("${report}" "--excellon-separate-th" "one drill file")

# A drill file that says two times what its holes are, or how large a tool is.
cp_fab_package("${p}")
file(REMOVE "${p}/fab-mini-NPTH.drl")
cp_fab_change("${p}/fab-mini-PTH.drl" "T1C0.400\n" "T1C0.400\nT3C2.200\n")
cp_fab_change("${p}/fab-mini-PTH.drl" "M30"
  "; #@! TF.FileFunction,NonPlated,1,4,NPTH\nT3\nX3.5Y-3.5\nM30")
cp_fab_check(3 "two functions" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-mini-PTH.drl" "" "two functions")
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-PTH.drl" "T1C0.400\n" "T1C0.900\nT1C0.400\n")
cp_fab_check(3 "two sizes of a tool" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-mini-PTH.drl" "" "two sizes of a tool")

# A mask, paste or legend file that removes material: the file is good, but its
# image is not known.
foreach(change "F_Mask.gts;openings" "F_Paste.gtp;openings" "F_Silkscreen.gto;silk_line_width"
    "F_Silkscreen.gto;silk_clearance" "F_Mask.gts;silk_clearance" "F_Mask.gts;test_access")
  list(GET change 0 name)
  list(GET change 1 limit)
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-${name}" "%LPC*%\n%ADD99C,0.1*%\nD99*\nX3000000Y-3000000D03*\n")
  cp_fab_check(3 "clear ${name}" "${p}" --board "${fab_board}" --access "${fab_fixture}/access.json")
  cp_fab_expect_reason("${report}" "${limit}" "clear_image" "fab-mini-${name}" "clear ${name}")
endforeach()

# KiCad writes each macro with one text. A macro with another text can be other copper.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "%AMRoundRect*\n" "%AMRoundRect*\n01,1,1.6,0,0*\n")
cp_fab_check(3 "circle in a macro" "${p}" --board "${fab_board}")
cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-mini-F_Cu.gtl" "" "circle in a macro")
message(STATUS "PASS installed_fab_package")
