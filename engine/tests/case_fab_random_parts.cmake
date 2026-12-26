# Random boards with pads that cover each other and with free pads of several parts. The real
# KiCad 10.0.9 made their files, and installed_fab_random_kicad makes them again.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_random.cmake")
cp_fab_begin("fab-random-parts")
# Two pads of one pin without a connection cover each other. A free pad can have parts that
# touch or overlap, with openings that are smaller than the pad.
cp_fab_random_saved("seams" "${base}/seams")
cp_fab_random_correct("seams" "${base}/seams" "${fab_fixture}/random/seams.kicad_pcb")
cp_fab_check(3 "seams alone" "${base}/seams")
# Without the board, nothing says that pads of one name are on one part.
foreach(check connections clearance)
  cp_fab_expect_reason("${report}" "${check}" "missing_input" "--board" "seams alone")
endforeach()
# KiCad can remove the unused copper of a hole also from the outer layers.
file(READ "${fab_fixture}/random/seams.kicad_pcb" text)
string(REPLACE "(keep_end_layers yes)" "(keep_end_layers no)" text "${text}")
file(WRITE "${base}/unused.kicad_pcb" "${text}")
cp_fab_check(3 "unused layers" "${base}/seams" --board "${base}/unused.kicad_pcb")
cp_fab_expect_no_difference("${report}" "unused layers")
cp_fab_expect_state("${report}" "connections" "pass" "unused layers")
cp_fab_random_rows("seams" "${base}/seams" "${fab_fixture}/random/seams.kicad_pcb")
cp_fab_random_saved("open-pins" "${base}/open-pins")
cp_fab_random_sharp("open-pins" "${base}/open-pins" "${fab_fixture}/random/open-pins.kicad_pcb")
message(STATUS "PASS installed_fab_random_parts")
