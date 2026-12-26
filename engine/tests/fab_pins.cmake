# Shared steps of the tests with more than one pad for one pin. KiCad gives each pad of a
# pin without a connection a net of its own with a generated name. A contact between such
# pads is correct. A contact between two real nets is a short circuit, also in one pin.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_random.cmake")
set(fab_thermal "unconnected-(U1-DRAIN-Pad57)")
set(fab_hole "unconnected-(H1-Pad1)")

# The other names of nets in each package with a short circuit: old, new, old, new.
set(fab_shorts two-nets net-and-open user-names hole other-pin)
set(fab_short_two-nets "${fab_thermal}" "GND" "${fab_thermal}_1" "+5V")
set(fab_short_net-and-open "${fab_thermal}" "GND")
# A net of the user can also have only pads of one pin.
set(fab_short_user-names "${fab_thermal}" "DRAIN_A" "${fab_thermal}_1" "DRAIN_B")
set(fab_short_hole "${fab_hole}" "GND" "${fab_hole}_3" "+5V")
# A net with a generated name also has a pad of J1, so it is a real net.
set(fab_short_other-pin "SPARE_A" "${fab_thermal}" "SPARE_B" "${fab_thermal}_1")

# The other names in each correct package. N/C is a pad without a net.
set(fab_contacts no-nets net-and-none)
set(fab_contact_no-nets "${fab_thermal}" "N/C")
set(fab_contact_net-and-none "${fab_thermal}" "DRAIN_A")
foreach(number 1 2 3 4 5)
  list(APPEND fab_contact_no-nets "${fab_thermal}_${number}" "N/C")
  list(APPEND fab_contact_net-and-none "${fab_thermal}_${number}" "N/C")
endforeach()

# Give a net of the board another name.
function(cp_fab_board_net path old new)
  set(net "(net \"${new}\")")
  if("${new}" STREQUAL "N/C")
    set(net "")
  endif()
  cp_fab_change("${path}" "(net \"${old}\")" "${net}")
endfunction()

# Give a net of a package another name, as KiCad writes it. The netlist has another name
# for each name with more than 14 characters.
function(cp_fab_package_net path old new)
  file(GLOB files "${path}/*_Cu.g*")
  foreach(file IN LISTS files)
    file(READ "${file}" text)
    string(REPLACE "%TO.N,${old}*%" "%TO.N,${new}*%" text "${text}")
    file(WRITE "${file}" "${text}")
  endforeach()
  set(space "              ")
  file(READ "${path}/fab-pins.d356" text)
  foreach(name old new)
    set(field "${${name}}")
    string(REGEX REPLACE "([()+])" "[\\1]" expression "${field}")
    if("${text}" MATCHES "P  NNAME([^ ]+) ${expression} +\n")
      set(field "${CMAKE_MATCH_1}")
    endif()
    string(SUBSTRING "${field}${space}" 0 14 ${name}_field)
  endforeach()
  string(REGEX REPLACE "([+])" "[\\1]" expression "${old_field}")
  string(REGEX REPLACE "\n(3[12]7)${expression}" "\n\\1${new_field}" text "${text}")
  file(WRITE "${path}/fab-pins.d356" "${text}")
endfunction()

# Remove the names from the copper files, as KiCad does with --no-netlist.
function(cp_fab_no_names path)
  file(GLOB files "${path}/*_Cu.g*")
  foreach(file IN LISTS files)
    file(READ "${file}" text)
    string(REGEX REPLACE "%T[OD][^\n]*\n" "" text "${text}")
    file(WRITE "${file}" "${text}")
  endforeach()
endfunction()

# Give all these nets of the package their other names.
function(cp_fab_package_nets path)
  while(ARGN)
    list(POP_FRONT ARGN old new)
    cp_fab_package_net("${path}" "${old}" "${new}")
  endwhile()
endfunction()

# Check the package with its board and alone. The state is for the contacts. The vias of the
# hole H1 are completely inside its pad, so they have no edges with a clearance. Alone,
# nothing says that the pads of one name are on one part.
function(cp_fab_expect_contacts label package board state)
  foreach(input board alone)
    set(arguments)
    if("${input}" STREQUAL "board")
      set(arguments --board "${board}")
    endif()
    cp_fab_check(3 "${label}, ${input}" "${package}" ${arguments})
    if("${state}" STREQUAL "pass")
      set(open "pass")
      if("${input}" STREQUAL "alone")
        set(open "not_checked")
      endif()
      # Without the names of the pads, the copper that touches a hole is one piece.
      set(near "${open}")
      if("${label}" MATCHES "names")
        set(near "pass")
      endif()
      cp_fab_expect_state("${report}" "hole_clearance" "${near}" "${label}, ${input}")
      cp_fab_expect_state("${report}" "connections" "${open}" "${label}, ${input}")
      # Without the names of the nets there is no pair of pads with a clearance.
      cp_fab_state("${report}" "clearance" clearance)
      if(NOT "${clearance}" STREQUAL "${open}" AND NOT ("${clearance}" STREQUAL "pass" AND "${label}" MATCHES "names"))
        message(FATAL_ERROR "${label}, ${input}: clearance is ${clearance}")
      endif()
      cp_fab_expect_no_difference("${report}" "${label}, ${input}")
    else()
      cp_fab_expect_state("${report}" "hole_clearance" "fail" "${label}, ${input}")
      cp_fab_expect_state("${report}" "connections" "fail" "${label}, ${input}")
      if(NOT "${label}" STREQUAL "hole")
        cp_fab_expect_state("${report}" "clearance" "fail" "${label}, ${input}")
      endif()
      cp_fab_expect_failure("${report}" "connections" "short_circuit" "" "" "${label}, ${input}")
    endif()
  endforeach()
  set(report "${report}" PARENT_SCOPE)
endfunction()
