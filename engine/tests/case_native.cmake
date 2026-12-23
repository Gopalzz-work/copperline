# Ticket #26: the commands lookup and preview. The nets are those of the netlist
# that KiCad wrote for this project. The edited sheets are those of another
# command or of a change that this script makes.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)
set(base "${WORK}/native")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/no-project")
set(kicad "${base}/kicad")
cp_install_stub("${kicad}" "10.0.8" "${part_commit}")
cp_install_stub("${base}/old" "9.0.0" "${part_commit}")
file(COPY "${FIXTURES}/schematic-check/project" DESTINATION "${base}")
set(project "${base}/project")

# Run one command. It never writes to the project.
function(native label status)
  cp_snapshot("${project}" before)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  cp_snapshot("${project}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: project")
  if(NOT "${ARGV2}" STREQUAL "relayout")
    cp_json_assert_off("${out}" "${label}" design_verified)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(refused label category reason status)
  native("${label}" "${status}" ${ARGN})
  cp_expect_error("${status}" "${out}" "${status}" "${category}" "${reason}"
    "${label}")
  cp_json_assert_off("${out}" "${label}: complete" complete)
endfunction()

# The pins of net number index as sorted text.
function(pins_of json index out_var)
  set(pins "")
  string(JSON count GET "${json}" nets ${index} pin_count)
  cp_json_length("${json}" length nets ${index} pins)
  cp_assert_eq("${length}" "${count}" "number of pins")
  set(at 0)
  while(at LESS count)
    string(JSON reference GET "${json}" nets ${index} pins ${at} reference)
    string(JSON pin GET "${json}" nets ${index} pins ${at} pin)
    list(APPEND pins "${reference}.${pin}")
    math(EXPR at "${at}+1")
  endwhile()
  list(SORT pins)
  set(${out_var} "${pins}" PARENT_SCOPE)
endfunction()

# Lookup
file(READ "${FIXTURES}/schematic-check/answers/netlist.xml" netlist)
string(REPLACE "<net " ";<net " nets "${netlist}")
list(POP_FRONT nets)
set(count 0)
foreach(net IN LISTS nets)
  string(REGEX MATCH "name=\"([^\"]*)\"" name "${net}")
  set(name "${CMAKE_MATCH_1}")
  set(expected "")
  string(REGEX MATCHALL "ref=\"[^\"]*\" pin=\"[^\"]*\"" nodes "${net}")
  foreach(node IN LISTS nodes)
    string(REGEX REPLACE "ref=\"([^\"]*)\" pin=\"([^\"]*)\"" "\\1.\\2" node
      "${node}")
    list(APPEND expected "${node}")
  endforeach()
  list(SORT expected)
  native("${name}" 0 lookup "${project}" --net "${name}")
  cp_json_assert_eq("${out}" "copperline.lookup.v1" "${name}" schema)
  cp_json_assert_on("${out}" "${name}" found)
  cp_json_assert_on("${out}" "${name}" complete)
  cp_json_length("${out}" found nets)
  cp_assert_eq("${found}" "1" "${name}: number of nets")
  pins_of("${out}" 0 pins)
  cp_assert_eq("${pins}" "${expected}" "${name}: pins of KiCad")
  math(EXPR count "${count}+1")
endforeach()
cp_assert_eq("${count}" "6" "nets of the project")
cp_json_assert_eq("${out}" "kicad_connections" "open check" not_checked 0 code)

# A local name exists in each instance of a sheet. The full name selects one.
native("both sheets" 0 lookup "${project}" --net BIAS)
cp_json_length("${out}" found nets)
cp_assert_eq("${found}" "2" "both sheets")
native("one sheet" 0 lookup "${project}/dual-follower.kicad_pro" --net
  /LEFT/BIAS)
cp_json_length("${out}" found nets)
cp_assert_eq("${found}" "1" "one sheet")
pins_of("${out}" 0 pins)
cp_assert_eq("${pins}" "R201.2;R202.1;U1.3" "one sheet: pins")
native("absent" 0 lookup "${project}" --net NONE)
cp_json_assert_off("${out}" "absent" found)
cp_json_assert_off("${out}" "absent" complete)

# Value: only the text of the field changes.
string(JSON revision GET "${out}" revision)
native("value" 0 preview "${project}" --sheet bias.kicad_sch --reference R302
  --value "4k7 1%" --revision "${revision}")
file(COPY "${project}/" DESTINATION "${base}/edited")
file(READ "${project}/bias.kicad_sch" text)
string(FIND "${text}" "(property \"Value\" \"10k\"" at)
string(SUBSTRING "${text}" 0 ${at} head)
string(SUBSTRING "${text}" ${at} -1 tail)
string(REGEX REPLACE "^\\(property \"Value\" \"10k\""
  "(property \"Value\" \"4k7 1%\"" tail "${tail}")
file(WRITE "${base}/expected.txt" "${head}${tail}")
file(SHA256 "${base}/expected.txt" hash)
if(NOT CMAKE_HOST_WIN32)
  cp_json_assert_eq("${out}" "${hash}" "value: sheet" sheet result_sha256)
endif()
file(SHA256 "${project}/bias.kicad_sch" hash)
cp_json_assert_eq("${out}" "${hash}" "value: source" sheet sha256)
cp_json_assert_eq("${out}" "10k" "value" changed_objects 0 before)
cp_json_assert_eq("${out}" "4k7 1%" "value" changed_objects 0 after)
cp_json_length("${out}" uses changed_objects 0 parts)
cp_assert_eq("${uses}" "2" "value: parts of both sheets")
cp_json_assert_off("${out}" "a preview is not complete" complete)
foreach(code IN ITEMS electrical_rules requirements simulation
    component_stress part_evidence)
  cp_part_find("${out}" "value" not_checked -- code "${code}" status
    not_checked)
  cp_part_find("${out}" "value" invalidated -- code "${code}")
endforeach()

# The result revision is the revision of the project after the edit.
string(JSON result_revision GET "${out}" result_revision)
file(WRITE "${base}/edited/bias.kicad_sch" "${head}${tail}")
if(NOT CMAKE_HOST_WIN32)
  native("edited" 0 lookup "${base}/edited" --net GND --revision
    "${result_revision}")
endif()

# Place: the sheet is that of the command that writes it.
native("place" 0 preview "${project}" --sheet bias.kicad_sch --reference R302
  --place)
string(JSON hash GET "${out}" sheet result_sha256)
native("relayout" 0 relayout "${project}" --sheet bias.kicad_sch --block R202
  --output "${base}/placed-bias")
file(SHA256 "${base}/placed-bias/bias.kicad_sch" written)
cp_assert_eq("${hash}" "${written}" "place: sheet with two instances")

# Refusals
refused("units in three groups" invalid_input divided_part 2 preview
  "${project}" --sheet dual-follower.kicad_sch --reference U1 --place)
set(value preview "${project}" --sheet bias.kicad_sch --value 1k)
refused("stale" stale_or_out_of_scope stale_revision 4 lookup "${base}/edited"
  --net GND --revision "${revision}")
refused("no part" invalid_input unknown_reference 2 ${value} --reference R9)
refused("no sheet" invalid_input unknown_sheet 2 preview "${project}" --sheet
  none.kicad_sch --reference R302 --value 1k)
refused("power flag" invalid_input power_symbol 2 preview "${project}" --sheet
  dual-follower.kicad_sch --reference "#FLG1003" --value VCC)
refused("part with three units" invalid_input invalid_target 2 preview
  "${project}" --sheet dual-follower.kicad_sch --reference U1 --value LM358)
refused("control character" invalid_input invalid_value 2 preview "${project}"
  --sheet bias.kicad_sch --reference R302 --value "1\tk")
refused("no project" invalid_input missing_project 2 lookup
  "${base}/no-project" --net GND)
foreach(arguments IN ITEMS "lookup" "lookup|${project}" "lookup|${project}|--net"
    "lookup|${project}|--net|A|--net|B" "lookup|${project}|--value|A"
    "lookup|${project}|--net|A|--revision|12"
    "lookup|${project}|${project}|--net|A" "preview|${project}"
    "preview|${project}|--sheet|bias.kicad_sch|--reference|R302"
    "preview|${project}|--sheet|bias.kicad_sch|--reference|R302|--place|--place"
    "preview|${project}|--sheet|bias.kicad_sch|--reference|R302|--place|--value|1k"
    "preview|${project}|--sheet|../bias.kicad_sch|--reference|R302|--place"
    "preview|--reference|R302|--sheet|bias.kicad_sch|--place")
  string(REPLACE "|" ";" list "${arguments}")
  refused("usage ${arguments}" invalid_input usage 2 ${list})
endforeach()
foreach(command IN ITEMS lookup preview)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err result ${command} --help)
  cp_assert_eq("${result}" "0" "${command} --help")
  cp_assert_match("${out}" "^Usage: copperline ${command} " "${command} --help")
endforeach()
set(kicad "${base}/old")
refused("old KiCad" environment unsupported_version 7 lookup "${project}" --net
  GND)

# The recovery texts name this document.
if(NOT EXISTS "${SOURCE_DIR}/docs/native-previews.md")
  cp_fail("docs/native-previews.md is missing")
endif()
