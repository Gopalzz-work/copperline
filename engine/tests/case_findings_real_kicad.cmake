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
# A fourth name on a net that already has three. KiCad also reports that this
# label has no other label.
random_change("another name" names.kicad_sch 2 0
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

check_installation()
message(STATUS "PASS installed_findings_real_kicad")
