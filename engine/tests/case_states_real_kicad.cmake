# Ticket #162 with the pinned KiCad 10: an object that is already on a net with a
# finding gets the same fault, one more unit is missing, or one more variable goes
# away. KiCad gives an equal report or names another object. The inputs of the rule
# must then make another finding.
cmake_policy(SET CMP0054 NEW)
set(real_case "states-real-kicad")
# One evaluation starts KiCad for each side, so a busy machine needs longer.
set(CP_RUN_TIMEOUT 120)
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

set(settings "{\"meta\":{\"filename\":\"p.kicad_pro\",\"version\":3},\"text_variables\":{\"B\":\"b\",\"RAIL\":\"LX\",\"V\":\"N0\",\"W\":\"G0\"}}\n")

# A line of a fixture starts with "= " for both projects, "0 " for the accepted one
# and "1 " for the changed one.
function(write_side source target side)
  file(READ "${FIXTURES}/net-state/${source}.txt" text)
  math(EXPR other "1 - ${side}")
  set(text "\n${text}")
  string(REGEX REPLACE "\n${other} [^\n]*" "" text "${text}")
  string(REGEX REPLACE "\n[=01] " "\n" text "${text}")
  file(WRITE "${target}" "${text}")
endfunction()

function(evaluate label state new)
  if(state STREQUAL "needs_review")
    set(code 3)
  else()
    set(code 0)
  endif()
  file(WRITE "${work}/0/p.kicad_pro" "${settings}")
  if(label STREQUAL "variable_gone")
    string(REPLACE "\"B\":\"b\"," "" settings "${settings}")
  endif()
  file(WRITE "${work}/1/p.kicad_pro" "${settings}")
  file(COPY "${work}/0/" DESTINATION "${work}/project")
  copperline("${label}" ${code} eval "${work}/project" --baseline "${work}/0"
    --proposed "${work}/1" --scope all)
  cp_json_assert_eq("${out}" "${state}" "${label}" state)
  string(JSON found GET "${out}" findings new)
  if((new AND found EQUAL 0) OR (NOT new AND NOT found EQUAL 0))
    cp_fail("${label}: ${found} new findings: ${out}")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(has_text label)
  foreach(text IN LISTS ARGN)
    string(FIND "${out}" "${text}" at)
    if(at EQUAL -1)
      cp_fail("${label}: no ${text}: ${out}")
    endif()
  endforeach()
endfunction()

# The rule must have a new finding. The other rules can have one too.
function(has_new label rule)
  string(JSON count LENGTH "${out}" findings items)
  math(EXPR last "${count} - 1")
  foreach(i RANGE "${last}")
    string(JSON kind GET "${out}" findings items ${i} kind)
    string(JSON subject GET "${out}" findings items ${i} subject)
    if(kind STREQUAL "finding_new" AND subject STREQUAL rule)
      return()
    endif()
  endforeach()
  cp_fail("${label}: no new ${rule}: ${out}")
endfunction()

set(rules label_leaves_wire label_dangling wire_leaves_label label_dangling
  parts_go_away label_dangling bus_name net_not_bus_member other_end
  unconnected_wire_endpoint local_label same_local_global_label text_variable
  label_dangling equal_uuids label_dangling more_units missing_unit
  variable_gone unresolved_variable bus_member pin_to_pin)
while(rules)
  list(POP_FRONT rules name rule)
  set(work "${base}/${name}")
  foreach(side IN ITEMS 0 1)
    write_side(${name} "${work}/${side}/p.kicad_sch" ${side})
    if(name STREQUAL "equal_uuids")
      write_side(${name}-ch1 "${work}/${side}/ch1.kicad_sch" ${side})
      write_side(${name}-ch2 "${work}/${side}/ch2.kicad_sch" ${side})
    elseif(name STREQUAL "bus_member")
      write_side(${name}-ch "${work}/${side}/ch.kicad_sch" ${side})
    endif()
  endforeach()
  evaluate(${name} needs_review TRUE)
  has_new(${name} ${rule})
  if(name STREQUAL "text_variable")
    has_text(${name} "has a text variable")
  elseif(name STREQUAL "equal_uuids")
    has_text(${name} "objects with equal UUIDs")
  elseif(name STREQUAL "more_units")
    has_new(${name} missing_input_pin)
  endif()
endwhile()

# A net that only moves is the same net. In no_uuids, a value changes far away, and
# KiCad names another label without a UUID in each run.
foreach(name IN ITEMS net_moves no_uuids no_uuids-2 no_uuids-3)
  string(REGEX REPLACE "-.*" "" source "${name}")
  set(work "${base}/${name}")
  write_side(${source} "${work}/0/p.kicad_sch" 0)
  write_side(${source} "${work}/1/p.kicad_sch" 1)
  evaluate(${name} ready_for_confirmation FALSE)
endforeach()

# Random projects of the test unit_net_property. In each one, the change makes or
# repairs a fault, and the list of the objects of the net alone does not show it.
set(sides before after)
foreach(seed IN ITEMS 268 309 589 2317 2527)
  set(work "${base}/seed-${seed}")
  file(MAKE_DIRECTORY "${work}")
  execute_process(COMMAND "${PROPERTY_EXE}" --write "${work}" ${seed}
    RESULT_VARIABLE result OUTPUT_VARIABLE word ERROR_VARIABLE error)
  if(NOT result EQUAL 0 OR NOT word MATCHES "^changed")
    cp_fail("seed ${seed}: ${result} ${word} ${error}")
  endif()
  foreach(side IN ITEMS 0 1)
    list(GET sides ${side} prefix)
    file(GLOB sheets "${work}/${prefix}-*.kicad_sch")
    foreach(sheet IN LISTS sheets)
      get_filename_component(name "${sheet}" NAME)
      string(REPLACE "${prefix}-" "" name "${name}")
      file(MAKE_DIRECTORY "${work}/${side}")
      file(RENAME "${sheet}" "${work}/${side}/${name}")
    endforeach()
  endforeach()
  evaluate("seed ${seed}" needs_review TRUE)
endforeach()

check_installation()
message(STATUS "PASS installed_states_real_kicad")
