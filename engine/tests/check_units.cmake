# Ticket #16: the state of a unit in KiCad 10.0.8 is that of its symbol, of each
# sheet above it and of the rule areas around it. The project "units" has the
# units 1 and 3 of U1 and U2 on the root sheet, and unit 2 in one file that the
# sheets LEFT (U1) and RIGHT (U2) of the sheet OUTER use.
cmake_policy(SET CMP0054 NEW)
set(UNITS "${FIXTURES}/schematic-check-units")
# The statements, and their names in the report.
set(unit_statements "(dnp no)=(dnp yes)" "(in_bom yes)=(in_bom no)"
  "(on_board yes)=(on_board no)")
set(unit_names "do not populate" "not in the bill of materials"
  "not on the board")

# Change one statement in the block that starts with the last of the given texts.
# Each text is searched after the one before it.
function(set_statement file from to)
  file(READ "${file}" text)
  set(head "")
  foreach(start IN LISTS ARGN ITEMS "${from}")
    string(FIND "${text}" "${start}" at)
    if(at EQUAL -1)
      cp_fail("${file} has no ${start}")
    endif()
    string(SUBSTRING "${text}" 0 ${at} part)
    string(APPEND head "${part}")
    string(SUBSTRING "${text}" ${at} -1 text)
  endforeach()
  string(LENGTH "${from}" length)
  string(SUBSTRING "${text}" ${length} -1 text)
  file(WRITE "${file}" "${head}${to}${text}")
endfunction()

# An area on one sheet file of the project. Its points are around the first
# symbol of the file.
function(add_area file from to)
  set(area "\t(rule_area
\t\t(exclude_from_sim no)
\t\t(in_bom yes)
\t\t(on_board yes)
\t\t(dnp no)
\t\t(polyline
\t\t\t(pts
\t\t\t\t(xy 38.1 38.1) (xy 63.5 38.1) (xy 63.5 63.5) (xy 38.1 63.5) (xy 38.1 38.1)
\t\t\t)
\t\t\t(stroke
\t\t\t\t(width 0)
\t\t\t\t(type dash)
\t\t\t)
\t\t\t(fill
\t\t\t\t(type none)
\t\t\t)
\t\t\t(uuid \"3f0b8a52-6c1d-4e7a-9b1f-5d2c7e8a9f01\")
\t\t)
\t)\n")
  string(FIND "${area}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("the area has no ${from}")
  endif()
  string(REPLACE "${from}" "${to}" area "${area}")
  file(READ "${file}" text)
  string(FIND "${text}" "\n\t(symbol\n" at)
  if(at EQUAL -1)
    string(FIND "${text}" "\n\t(sheet\n" at)
  endif()
  math(EXPR at "${at} + 1")
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  file(WRITE "${file}" "${head}${area}${tail}")
endfunction()
