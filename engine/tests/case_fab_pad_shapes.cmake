# The shapes of the pads and of their openings: free pads, another shape with the same
# box, and a much smaller opening.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_margins.cmake")
cp_fab_begin_margins("fab-pad-shapes")

# The shapes of a custom pad: an arc, a curve, a rectangle with round corners, a
# polygon with an arc and a circle.
foreach(change
    "U3 pin 1|(mid -1 0)|(mid -0.95 0)" "U3 pin 1|(end -1 0)|(end -1.2 0)"
    "U3 pin 2|(xy 1 -0.6)|(xy 1 -0.5)" "U3 pin 2|(xy 0 1) (xy 1 1)|(xy 0 1.1) (xy 1 1)"
    "U3 pin 3|(radius 0.3)|(radius 0.25)" "U3 pin 3|(end 0.9 1.1)|(end 0.9 1.15)"
    "U3 pin 4|(mid 1.3 0)|(mid 1.35 0)" "U3 pin 4|(end -0.3 0)|(end -0.27 0)"
    "U3 pin 4|(xy -0.8 0.8)|(xy -0.8 0.75)")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 pad)
  list(GET change 1 old)
  list(GET change 2 new)
  cp_fab_margin_board("${old}" "${new}" "${new}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "${pad}" "fab-margins-F_Cu.gtl" "${pad} with ${new}")
endforeach()

# Another shape with the same box. Its edge touches the edge of the pad, but it
# has no copper at the corners of the pad.
foreach(change "D10*\n%TO.P,U1,1*%|D16*\n%TO.P,U1,1*%|U1 pin 1" "D11*\n%TO.P,U1,4*%|D12*\n%TO.P,U1,4*%|U1 pin 4"
    "RoundRect,0.250000X-0.250000X-0.750000X0.250000X-0.750000X0.250000X0.750000X-0.250000X0.750000|RoundRect,0.270000X-0.230000X-0.730000X0.230000X-0.730000X0.230000X0.730000X-0.230000X0.730000|U1 pin 6"
    "D11*\n%TO.P,U1,4*%|D13*\n%TO.P,U1,4*%|U1 pin 5" "D12*\n%TO.P,U1,6*%|D13*\n%TO.P,U1,6*%|U1 pin 6")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 pad)
  cp_fab_margin_file("-F_Cu.gtl" "${old}" "${new}" "other shape of ${pad}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "${pad}" "" "other shape of ${pad}")
endforeach()

# A much smaller opening of the paste at a pad with negative margins: a rectangle,
# an oval and a pad with a cut corner.
foreach(change "D11*\nX14600000|D18*\nX14600000|U1 pin 4" "D14*\nX21200000|D12*\nX21200000|U1 pin 7"
    "D15*\nX23400000|D12*\nX23400000|U1 pin 8")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 pad)
  cp_fab_margin_file("-F_Paste.gtp" "${old}" "${new}" "smaller paste of ${pad}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "${pad}" "smaller paste of ${pad}")
endforeach()

# The pads 4 and 5 of U3 have a ring with a hole. Fill the hole in the file. All
# other edges stay the same. The hole of pad 5 is only between circles.
foreach(change
    "U3 pin 4|0.052661,-1.200000,0.052661,|0.052661,-1.394867,0.078316,|4,1,60,0.837039|4,1,44,0.837039"
    "U3 pin 5|0.350000,0.052661,0.350000,-0.052661|-0.243586,0.052661,-0.207867|4,1,64,0.979610|4,1,39,0.979610")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 pad)
  list(GET change 1 first)
  list(GET change 2 last)
  list(GET change 3 old)
  list(GET change 4 new)
  cp_fab_margins()
  file(READ "${p}/fab-margins-F_Cu.gtl" text)
  string(FIND "${text}" "${first}" start)
  string(FIND "${text}" "${last}" end)
  if(start EQUAL -1 OR end LESS start)
    message(FATAL_ERROR "The file has no pad with a hole")
  endif()
  string(SUBSTRING "${text}" 0 ${start} head)
  string(SUBSTRING "${text}" ${end} -1 tail)
  string(REPLACE "${old}" "${new}" head "${head}")
  file(WRITE "${p}/fab-margins-F_Cu.gtl" "${head}${tail}")
  cp_fab_check(3 "filled hole of ${pad}" "${p}" --board "${board}")
  cp_fab_expect_state("${report}" "connections" "pass" "filled hole of ${pad}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "${pad}" "" "filled hole of ${pad}")
endforeach()
# The same arc from its other end.
cp_fab_margins()
file(COPY_FILE "${board}" "${changed}")
cp_fab_change("${changed}" "(start 0 1)" "(start 0 -1)")
cp_fab_change("${changed}" "(mid -1 0)\n\t\t\t\t\t(end 0 -1)" "(mid -1 0)\n\t\t\t\t\t(end 0 1)")
cp_fab_check(3 "other end of an arc" "${p}" --board "${changed}")
cp_fab_expect_state("${report}" "copper" "pass" "other end of an arc")
foreach(shape 1 2 3 4)
  cp_fab_margin_file("-F_Cu.gtl" "FreePoly${shape},0.000000*%" "FreePoly${shape},180.000000*%" "turned shape ${shape}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "U3 pin ${shape}" "" "turned shape ${shape}")
endforeach()

# A shape of a pad that is larger than each possible board.
cp_fab_margin_board("(end 1 0.4)" "(end 1 4294967296)" "very large shape")
cp_fab_expect_failure("${report}" "copper" "pad_differs" "" "" "very large shape")
message(STATUS "PASS installed_fab_pad_shapes")
