# Free pad shapes with very many points. Each check must end after a short time
# and must look at all lines of the shape.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-points")
set(changed "${base}/changed.kicad_pcb")

# Write the board with a text many times before a point of pad 4 of U3.
function(cp_fab_points count text point)
  file(COPY_FILE "${fab_fixture}/fab-margins.kicad_pcb" "${changed}")
  string(REPEAT "${text}" ${count} many)
  cp_fab_change("${changed}" "${point}" "${many}${point}")
endfunction()

# One point many times gives the same shape, so also the same result.
cp_fab_points(60000 "(xy -0.8 0.8) " "(xy -0.8 0.8)")
cp_fab_timed("one point many times" "${fab_fixture}/margins" --board "${changed}")
cp_fab_expect_state("${report}" "copper" "pass" "one point many times")

# Many very short lines.
cp_fab_points(60000 "(xy -0.8 0.8) (xy -0.80001 0.8) " "(xy -0.8 0.8)")
cp_fab_timed("many short lines" "${fab_fixture}/margins" --board "${changed}")
cp_fab_expect_reason("${report}" "copper" "limit_reached" "" "many short lines")

# Lines that are after the first few hundred lines of the shape.
cp_fab_points(300 "(xy -0.8 -0.8) (xy -0.80001 -0.8) " "(xy -0.8 -0.8)")
cp_fab_timed("many lines" "${fab_fixture}/margins" --board "${changed}")
cp_fab_expect_state("${report}" "copper" "pass" "many lines")
cp_fab_change("${changed}" "(xy -0.8 0.8)" "(xy -0.8 0.75)")
cp_fab_timed("another late line" "${fab_fixture}/margins" --board "${changed}")
cp_fab_expect_failure("${report}" "copper" "pad_differs" "U3 pin 4" "" "another late line")
message(STATUS "PASS installed_fab_points")
