# Ticket #158 with the pinned KiCad 10: the same files and the same request give
# the same findings and the same digest in each run.
cmake_policy(SET CMP0054 NEW)
set(real_case "findings-real-kicad")
# One evaluation starts KiCad for each side, so a busy machine needs longer.
set(CP_RUN_TIMEOUT 120)
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
set(project "${base}/project")

function(evaluate label state)
  cp_snapshot("${project}" files)
  copperline("${label}" 0 eval "${project}" --edit-sheet
    random-findings.kicad_sch --edit-ref R9 --edit-value 22k)
  cp_snapshot("${project}" after)
  cp_assert_unchanged("${files}" "${after}" "${label}")
  cp_json_assert_eq("${out}" "${state}" "${label}: state ${out}" state)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# No finding is new or fixed.
function(same_findings label)
  cp_json_assert_eq("${out}" "0" "${label}: new" findings new)
  cp_json_assert_eq("${out}" "0" "${label}: fixed" findings fixed)
endfunction()

# In this project, KiCad takes a pin of each symbol off the grid and the second
# name of each net at random: visible, hidden and mixed pins, two pins with one
# number, texts that are no part number, a part with two units, and nets with three
# labels. The files have a UUID only for the pins of R16 and of R18 to R21, which have two
# pins with one number. One pin of R16 is off the grid, and the other one is an output
# on a net with another output. The others have both pins off the grid, with other
# names and types. The preview must be equal in each run.
file(COPY "${FIXTURES}/random-findings/" DESTINATION "${project}")
foreach(sheet IN ITEMS random-findings child names)
  file(READ "${project}/${sheet}.kicad_sch" text)
  string(REGEX MATCHALL "\\(pin \"[^\"]*\" \\(uuid \"f" uuids "${text}")
  string(REGEX MATCHALL "\\(pin \"" entries "${text}")
  list(LENGTH uuids known)
  list(LENGTH entries count)
  if(NOT count EQUAL known OR NOT "${sheet} ${count}" MATCHES
      "^(random-findings 0|child 2|names 8)$")
    cp_fail("the fixture has another pin with a UUID: ${sheet}")
  endif()
endforeach()
set(first "")
foreach(run RANGE 1 5)
  evaluate("random ${run}" ready_for_confirmation)
  same_findings("random ${run}")
  string(JSON digest GET "${out}" digest)
  if(first STREQUAL "")
    set(first "${digest}")
  endif()
  cp_assert_eq("${digest}" "${first}" "random ${run}: digest")
endforeach()
copperline("apply" 0 eval "${project}" --apply "${first}")
cp_json_assert_eq("${out}" "applied" "apply" state)
file(REMOVE_RECURSE "${project}")
file(COPY "${FIXTURES}/random-findings/" DESTINATION "${project}")

# The accepted findings of this project. The file is equal in each run, and each
# later change shows as it is.
foreach(name IN ITEMS random again more)
  copperline("random: accept" 0 generate expectation --project "${project}"
    --output "${base}/${name}.json")
  cp_assert_file_equal("${base}/${name}.json" "${base}/random.json"
    "random: ${name}")
endforeach()
copperline("random: check" 0 check schematic "${project}" --expect
  "${base}/random.json")
same_findings("random: check")
copperline("random: upgrade" 3 check upgrade "${project}")
same_findings("random: upgrade")

function(random_change label file new fixed)
  file(READ "${FIXTURES}/random-findings/${file}" text)
  string(FIND "${text}" ";" at)
  if(NOT at EQUAL -1)
    cp_fail("${file} has a list")
  endif()
  set(changed "${text}")
  while(ARGN)
    list(POP_FRONT ARGN from to)
    string(FIND "${changed}" "${from}" at)
    if(at EQUAL -1)
      cp_fail("${label}: ${file} has no text: ${from}")
    endif()
    string(REPLACE "${from}" "${to}" changed "${changed}")
  endwhile()
  file(WRITE "${project}/${file}" "${changed}")
  copperline("${label}" 3 check schematic "${project}" --expect
    "${base}/random.json")
  cp_json_assert_eq("${out}" "${new}" "${label}: new" findings new)
  cp_json_assert_eq("${out}" "${fixed}" "${label}: fixed" findings fixed)
  file(WRITE "${project}/${file}" "${text}")
endfunction()

# Unit 1 goes to the place of unit 2 on the grid, and unit 2 to the place of
# unit 1. The pins of unit 2 are then where those of unit 1 were.
random_change("another unit" child.kicad_sch 1 1
  "(at 120 60 0)" "(at 1 1 0)" "(at 152.4 63.5 0)" "(at 120 60 0)"
  "(at 1 1 0)" "(at 152.4 63.5 0)")
# A fourth name on a net that already has three. The connections of the net are then
# not the same, so each finding of this net is another one. The net has no pin, so
# KiCad also reports its labels.
random_change("another name" names.kicad_sch 6 5
  "\t(global_label \"CY0\" " "\t(global_label \"ZY0\" (shape input) (at 129.54 101.6 0) (effects (font (size 1.27 1.27))) (uuid \"90000000-0000-4000-8000-000000000001\"))\n\t(global_label \"CY0\" ")

# Each of eight sheets has a net with two labels, and a hidden power input of a part
# is its third name. KiCad takes one of the two other names at random. A sheet of its
# own makes that visible: on one sheet, KiCad changes its answer for a few nets only.
file(REMOVE_RECURSE "${project}")
file(READ "${FIXTURES}/hidden-power/sheet.kicad_sch" sheet)
set(id "0000000-0000-4000-8000-00000000000")
set(sheets "")
foreach(at RANGE 1 8)
  string(REPLACE "/b${id}1\"" "/@\"" text "${sheet}")
  string(REPLACE "-8000-0000" "-8000-${at}000" text "${text}")
  string(REPLACE "/a0000000-0000-4000-8000-${at}000" "/a0000000-0000-4000-8000-0000"
    text "${text}")
  string(REPLACE "/@\"" "/b${id}${at}\"" text "${text}")
  string(REPLACE "Y\"" "Y${at}\"" text "${text}")
  string(REPLACE "\"U1\"" "\"U${at}\"" text "${text}")
  file(WRITE "${project}/sheet${at}.kicad_sch" "${text}")
  math(EXPR x "${at} * 25")
  string(APPEND sheets "(sheet (at ${x} 25) (size 20 10) (uuid \"b${id}${at}\") (property \"Sheetname\" \"S${at}\" (at ${x} 24 0)) (property \"Sheetfile\" \"sheet${at}.kicad_sch\" (at ${x} 36 0)) (instances (project \"hidden-power\" (path \"/a${id}1\" (page \"1${at}\")))))\n")
endforeach()
file(WRITE "${project}/hidden-power.kicad_sch" "(kicad_sch (version 20260306) (generator \"eeschema\") (generator_version \"10.0\") (uuid \"a${id}1\") (paper \"A4\") (lib_symbols)\n${sheets}(sheet_instances (path \"/\" (page \"1\"))))\n")
file(WRITE "${project}/hidden-power.kicad_pro" "{\"meta\":{\"filename\":\"hidden-power.kicad_pro\",\"version\":3}}\n")
foreach(run RANGE 1 4)
  copperline("hidden power: accept" 0 generate expectation --project "${project}"
    --output "${base}/power-${run}.json")
  cp_assert_file_equal("${base}/power-${run}.json" "${base}/power-1.json"
    "hidden power: ${run}")
endforeach()
file(READ "${base}/power-1.json" text)
foreach(at RANGE 1 8)
  foreach(name IN ITEMS "Label 'CY${at}'" "Hidden power pin 'VY${at}'")
    string(FIND "${text}" "${name}" found)
    if(found EQUAL -1)
      cp_fail("hidden power: no finding for ${name}")
    endif()
  endforeach()
endforeach()

# Ticket #162: one sheet for each rule that KiCad reports one time for a net. The
# accepted project has one fault on each net. The changed project has one more
# object on the same net, on the lines with a UUID that starts with 99 and for the
# pin 99. KiCad names one or two objects of the net, so the finding must have all.
set(sheets bus_to_net_conflict net_not_bus_member wire_dangling pin_not_connected
  pin_stack bus_to_bus_conflict no_connect_connected no_connect_pin label_dangling
  pin_to_pin pin_not_driven power_pin_not_driven power_far no_connect_dangling)
function(make_nets directory)
  file(REMOVE_RECURSE "${directory}")
  file(COPY "${FIXTURES}/net-members/" DESTINATION "${directory}")
  foreach(sheet IN LISTS sheets)
    if(NOT sheet IN_LIST ARGN)
      file(READ "${directory}/${sheet}.kicad_sch" text)
      string(REGEX REPLACE "[^\n]*\"99[^\n]*\n" "" text "${text}")
      file(WRITE "${directory}/${sheet}.kicad_sch" "${text}")
    endif()
  endforeach()
endfunction()

# The difference must have this rule and all of these texts.
function(has_members label kind rule)
  string(JSON count LENGTH "${out}" differences items)
  math(EXPR last "${count} - 1")
  foreach(i RANGE "${last}")
    string(JSON item GET "${out}" differences items ${i})
    string(JSON found GET "${item}" kind)
    string(JSON subject GET "${item}" subject)
    if(found STREQUAL kind AND subject STREQUAL rule)
      set(missing "")
      foreach(member IN LISTS ARGN)
        string(FIND "${item}" "${member}" at)
        if(at EQUAL -1)
          set(missing "${member}")
        endif()
      endforeach()
      if(missing STREQUAL "")
        return()
      endif()
    endif()
  endforeach()
  cp_fail("${label}: no ${kind} of ${rule} with ${ARGN}: ${out}")
endfunction()

function(more_objects rule old new)
  has_members("one more object" finding_fixed ${rule} "${old}")
  has_members("one more object" finding_new ${rule} "${new}" ${ARGN})
endfunction()

make_nets("${project}")
foreach(run RANGE 1 4)
  copperline("nets: accept" 0 generate expectation --project "${project}"
    --output "${base}/nets-${run}.json")
  cp_assert_file_equal("${base}/nets-${run}.json" "${base}/nets-1.json"
    "nets: ${run}")
endforeach()
make_nets("${base}/baseline")
make_nets("${base}/proposed" ${sheets})
copperline("nets: one more object" 3 eval "${project}" --baseline
  "${base}/baseline" --proposed "${base}/proposed" --scope all)
cp_json_assert_eq("${out}" "needs_review" "nets: one more object" state)
make_nets("${project}" ${sheets})
copperline("nets: check" 3 check schematic "${project}" --expect
  "${base}/nets-1.json")
more_objects(bus_to_net_conflict "all 3 objects" "all 4 objects" "Label 'BN1'")
more_objects(net_not_bus_member "all 2 objects" "all 3 objects" "Label 'ZZ'")
more_objects(wire_dangling "all 5 objects" "all 6 objects")
more_objects(pin_not_connected "#PWR12 Pin 1" "#PWR13 Pin 1" "all 3 objects")
more_objects(pin_not_connected "Symbol U1 Pin 2 " "Symbol U1 Pin 99 " "all 3 objects")
more_objects(bus_to_bus_conflict "all 2 objects" "all 3 objects" "label 'PC{}'")
more_objects(no_connect_connected "Symbol U12 Pin 1" "Symbol U13 Pin 1"
  "all 4 objects")
more_objects(no_connect_connected "all 5 objects" "all 6 objects" "Symbol U21 Pin 1")
more_objects(label_dangling "Label 'LX'" "all 2 objects" "Label 'LX'")
more_objects(pin_to_pin "Symbol U32 Pin 1" "Symbol U33 Pin 1" "all 3 objects")
more_objects(pin_not_driven "Symbol U42 Pin 1" "Symbol U43 Pin 1" "all 3 objects")
# This net is on two sheets, and each of them has a new pin.
more_objects(power_pin_not_driven "Symbol U51 Pin 1" "Symbol U53 Pin 1"
  "Symbol U54 Pin 1" "all 6 objects")
more_objects(no_connect_dangling "No-connect mark" "all 2 objects")

# The two free labels with one name alone, and then an edit of a value that does
# not change a net.
make_nets("${project}")
make_nets("${base}/proposed" label_dangling)
copperline("one more label" 3 eval "${project}" --baseline "${base}/baseline"
  --proposed "${base}/proposed" --scope all)
cp_json_assert_eq("${out}" "needs_review" "one more label" state)
cp_json_assert_eq("${out}" "1" "one more label: new" findings new)
cp_json_assert_eq("${out}" "1" "one more label: fixed" findings fixed)
make_nets("${project}" ${sheets})
foreach(run RANGE 1 2)
  copperline("nets: value" 0 eval "${project}" --edit-sheet net-members.kicad_sch
    --edit-ref R1 --edit-value 22k)
  cp_json_assert_eq("${out}" "ready_for_confirmation" "nets: value" state)
  same_findings("nets: value")
  string(JSON digest GET "${out}" digest)
  if(run EQUAL 1)
    set(first "${digest}")
  endif()
  cp_assert_eq("${digest}" "${first}" "nets: value: digest")
endforeach()

# KiCad gives an object without a UUID a new one in each run, and it reports the
# label at the root sheet. Copperline cannot find the label, and it says so.
make_nets("${project}")
file(READ "${project}/label_dangling.kicad_sch" text)
string(REGEX REPLACE " \\(uuid \"e1[^\"]*\"\\)" "" text "${text}")
file(WRITE "${project}/label_dangling.kicad_sch" "${text}")
copperline("lost net" 3 eval "${project}" --edit-sheet net-members.kicad_sch
  --edit-ref R1 --edit-value 22k)
cp_json_assert_eq("${out}" "needs_review" "lost net" state)
cp_json_assert_eq("${out}" "1" "lost net: new" findings new)
cp_json_assert_eq("${out}" "1" "lost net: fixed" findings fixed)
string(FIND "${out}" "because it cannot find this object" at)
if(at EQUAL -1)
  cp_fail("lost net: no reason: ${out}")
endif()

check_installation()
message(STATUS "PASS installed_findings_real_kicad")
