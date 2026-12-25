# Two random boards with all shapes of pads. The real KiCad 10.0.9 made their files, and
# installed_fab_random_kicad proves that they are still what KiCad makes.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_random.cmake")
cp_fab_begin("fab-random")
foreach(name margins no-holes)
  cp_fab_random_saved("${name}" "${base}/${name}")
  cp_fab_random_correct("${name}" "${base}/${name}" "${fab_fixture}/random/${name}.kicad_pcb")
endforeach()
cp_fab_random_faults("margins" "${base}/margins" "${fab_fixture}/random/margins.kicad_pcb")
# Without a hole and without the board, nothing shows the origin of pads with one offset.
cp_fab_check(3 "no holes alone" "${base}/no-holes")
cp_fab_expect_reason("${report}" "connections" "missing_input" "--board" "no holes alone")
message(STATUS "PASS installed_fab_random")
