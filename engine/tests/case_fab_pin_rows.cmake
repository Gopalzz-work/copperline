# Contacts of pads without a net, names that the netlist cuts, and rows of the netlist that
# belong to other pads. The board is the one of installed_fab_pins.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_pins.cmake")
cp_fab_begin("fab-pin-rows")
set(board "${fab_fixture}/fab-pins.kicad_pcb")
set(package "${base}/pins")
file(COPY "${fab_fixture}/pins/" DESTINATION "${package}")
cp_fab_random_documents("${package}")
set(top "${base}/fault/fab-pins-F_Cu.gtl")
set(bottom "${base}/fault/fab-pins-B_Cu.gbl")
set(netlist "${base}/fault/fab-pins.d356")
# The first via of the pin U1.57 in the copper files.
set(via "X10700000Y-11100000D03[*]\n")

function(cp_fab_expect_short label)
  cp_fab_check(3 "${label}" "${base}/fault")
  cp_fab_expect_failure("${report}" "connections" "short_circuit" "${ARGV1}" "${ARGV2}" "${label}")
endfunction()

function(cp_fab_expect_open label object)
  cp_fab_check(3 "${label}" "${base}/fault")
  cp_fab_expect_state("${report}" "connections" "not_checked" "${label}")
  cp_fab_expect_reason("${report}" "connections" "missing_input" "${object}" "${label}")
endfunction()

# A pad without a net can touch a pad of the same pin, also when that pad has a net.
foreach(name IN LISTS fab_contacts)
  cp_fab_fresh("${package}")
  file(COPY_FILE "${board}" "${base}/${name}.kicad_pcb")
  set(pairs "${fab_contact_${name}}")
  cp_fab_package_nets("${base}/fault" ${pairs})
  while(pairs)
    list(POP_FRONT pairs old new)
    cp_fab_board_net("${base}/${name}.kicad_pcb" "${old}" "${new}")
  endwhile()
  cp_fab_expect_contacts("${name}" "${base}/fault" "${base}/${name}.kicad_pcb" "pass")
  cp_fab_no_names("${base}/fault")
  cp_fab_expect_contacts("${name} without names" "${base}/fault" "${base}/${name}.kicad_pcb" "pass")
endforeach()

# Pads without a net of two pins, and a pad with a net, are not one pin.
cp_fab_fresh("${package}")
cp_fab_package_nets("${base}/fault" ${fab_contact_no-nets})
foreach(file "${top}" "${bottom}")
  cp_fab_change_first("${file}" "${via}"
    "%TO.P,U1,58*%\nX10700000Y-11100000D03*\n%TO.P,U1,57*%\n")
  cp_fab_change_first("${file}" "%TO.N,N/C[*]%\nX12900000Y-11100000D03" "%TO.N,DRAIN_A*%\nX12900000Y-11100000D03")
endforeach()
cp_fab_change_first("${netlist}" "57  ( D0118PA00X[+]004213Y-004370)" "58  @CMAKE_MATCH_1@")
cp_fab_change_first("${netlist}" "N/C           ( *U1    -57   D0118PA00X[+]005079Y-004370)" "DRAIN_A       @CMAKE_MATCH_1@")
cp_fab_expect_short("two pins without a net" "no net" "DRAIN_A")

# Pads of two parts without a net touch.
cp_fab_fresh("${package}")
cp_fab_package_nets("${base}/fault" ${fab_contact_no-nets} "${fab_hole}" "N/C")
cp_fab_change("${top}" "G04 APERTURE END LIST*" "%ADD40C,0.200000*%\nG04 APERTURE END LIST*")
cp_fab_draw("${top}" "D40*\nX12000000Y-12000000D02*\nX30000000Y-10000000D01*\n")
cp_fab_expect_short("two parts without a net" "no net" "")

# The netlist cuts the names of two parts or two pins to equal names. The files have the
# complete names.
foreach(names "SWITCH1,57|SWITCH2,57|SWITCH-57  " "U1,1057A|U1,1057B|U1    -1057")
  string(REPLACE "|" ";" names "${names}")
  list(GET names 0 first)
  list(GET names 1 second)
  list(GET names 2 short)
  cp_fab_fresh("${package}")
  cp_fab_change("${netlist}" "U1    -57  " "${short}")
  foreach(file "${top}" "${bottom}")
    cp_fab_change("${file}" "%TO.P,U1,57*%" "%TO.P,${first}*%")
  endforeach()
  file(COPY "${base}/fault/" DESTINATION "${base}/equal")
  cp_fab_check(3 "long names of ${first}" "${base}/fault")
  cp_fab_expect_reason("${report}" "connections" "missing_input" "--board" "long names of ${first}")
  foreach(file "${top}" "${bottom}")
    cp_fab_change_first("${file}" "${via}"
      "%TO.P,${second}*%\nX10700000Y-11100000D03*\n%TO.P,${first}*%\n")
  endforeach()
  cp_fab_expect_short("contact of ${first} and ${second}" "" "")
endforeach()

# The start of only one net name is not in the netlist.
set(long "-A_VERY_LONG_NAME_OF_A_PIN_WITHOUT_A_CONNECTION_ON_U1-Pad57")
foreach(name "${fab_thermal}" "${fab_thermal}_1")
  cp_fab_fresh("${package}")
  cp_fab_no_names("${base}/fault")
  cp_fab_change("${netlist}" "${name} " "${long} ")
  cp_fab_expect_open("cut name of ${name}" "names of the nets in the copper files")
endforeach()

# One of the pads of a pin has no row.
cp_fab_fresh("${package}")
cp_fab_change_first("${netlist}" "\n327M000E[^\n]*" "")
cp_fab_check(3 "one pad without a row" "${base}/fault")
cp_fab_expect_failure("${report}" "connections" "point_missing" "U1 pin 57" "${fab_thermal}_5" "one pad without a row")
# Two rows are at one via. All pads of the pin have a row, but one via has no copper of it.
cp_fab_fresh("${package}")
cp_fab_change("${netlist}" "X+012756Y-011024" "X+012479Y-011692")
cp_fab_check(3 "two rows at one via" "${base}/fault")
cp_fab_state("${report}" "connections" state)
if("${state}" STREQUAL "pass")
  message(FATAL_ERROR "Two rows at one via gave a pass")
endif()

# A flash directly after another one at the same place is a piece of it only with all names.
foreach(names "U9,1|SPARE_B" "J1,9|SPARE_B" "J1,4|GND")
  string(REPLACE "|" ";" names "${names}")
  list(GET names 0 pad)
  list(GET names 1 net)
  string(REPLACE "," " pin " object "${pad}")
  cp_fab_fresh("${package}")
  cp_fab_change_first("${top}" "X15500000Y-32000000D03[*]\n"
    "X15500000Y-32000000D03*\n%TO.P,${pad}*%\n%TO.N,${net}*%\nX15500000Y-32000000D03*\n")
  cp_fab_check(3 "other pad ${pad} ${net}" "${base}/fault")
  cp_fab_expect_failure("${report}" "connections" "point_missing" "${object}" "${net}" "other pad ${pad} ${net}")
endforeach()
# More pieces of one pad.
cp_fab_fresh("${package}")
cp_fab_change_first("${top}" "X15500000Y-32000000D03[*]\n"
  "X15500000Y-32000000D03*\nX15500000Y-32000000D03*\nX15500000Y-32000000D03*\nX15500000Y-32000000D03*\n")
cp_fab_check(3 "more pieces" "${base}/fault" --board "${board}")
cp_fab_expect_state("${report}" "connections" "pass" "more pieces")

# A netlist can name the last layer with a larger number.
cp_fab_fresh("${package}")
cp_fab_change_first("${netlist}" "(U1    -57         )A02" "@CMAKE_MATCH_1@A04")
cp_fab_expect_contacts("larger number of the last layer" "${base}/fault" "${board}" "pass")
# A flash without a size has no copper.
cp_fab_fresh("${package}")
cp_fab_change("${top}" "G04 APERTURE END LIST*" "%ADD40C,0.000000*%\nG04 APERTURE END LIST*")
cp_fab_draw("${top}" "D40*\nX20000000Y-20000000D03*\n")
cp_fab_check(3 "flash without a size" "${base}/fault" --board "${board}")
cp_fab_expect_state("${report}" "connections" "pass" "flash without a size")

# Without the names, nothing shows which copper is a net tie.
foreach(name round margins)
  cp_make_empty("${base}/fault")
  file(COPY "${fab_fixture}/${name}/" DESTINATION "${base}/fault")
  cp_fab_check(3 "${name}" "${base}/fault" --board "${fab_fixture}/fab-${name}.kicad_pcb")
  cp_fab_expect_state("${report}" "connections" "pass" "${name}")
  cp_fab_no_names("${base}/fault")
  cp_fab_check(3 "${name} without names" "${base}/fault" --board "${fab_fixture}/fab-${name}.kicad_pcb")
  cp_fab_expect_state("${report}" "connections" "not_checked" "${name} without names")
  cp_fab_expect_reason("${report}" "connections" "missing_input"
    "names of the nets in the copper files" "${name} without names")
endforeach()

# A row with another part at the pads and the drawing of a net tie. The copper of the tie
# belongs to a row only when the net is the same.
foreach(place "X+004921" "X+004528")
  cp_make_empty("${base}/fault")
  file(COPY "${fab_fixture}/round/" DESTINATION "${base}/fault")
  cp_fab_change("${base}/fault/fab-round.d356" "NT1   -2          A01X+004921" "NX1   -2          A01${place}")
  cp_fab_check(3 "row of a net tie at ${place}" "${base}/fault" --board "${fab_fixture}/fab-round.kicad_pcb")
  cp_fab_expect_failure("${report}" "connections" "point_missing" "NT1 pin 2" "AGND" "row of a net tie at ${place}")
endforeach()
cp_fab_expect_failure("${report}" "connections" "short_circuit" "AGND" "GND" "row at the other net")
# A hole in the drawing of a net tie does not belong to one of its nets.
cp_make_empty("${base}/fault")
file(COPY "${fab_fixture}/round/" DESTINATION "${base}/fault")
cp_fab_change("${base}/fault/fab-round-PTH.drl" "X19.5Y7.0\n" "X19.5Y7.0\nX12.0Y7.0\n")
cp_fab_check(3 "hole in a net tie" "${base}/fault" --board "${fab_fixture}/fab-round.kicad_pcb")
cp_fab_expect_state("${report}" "drill" "fail" "hole in a net tie")
message(STATUS "PASS installed_fab_pin_rows")
