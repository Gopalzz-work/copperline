# Draw pictures of a small board with the installed command. KiCad is not
# needed. The hashes prove that each platform makes the same picture.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/view")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/out")
file(COPY "${FIXTURES}/board-views/small.kicad_pcb" DESTINATION "${base}/in")
set(board "${base}/in/small.kicad_pcb")
cp_snapshot("${base}/in" before)

macro(cp_view)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res inspect view ${ARGN})
  cp_assert_empty_stderr("${err}" "inspect view")
endmacro()

# Join the lines of one page in the variable text. Each line ends with "\n".
macro(cp_view_page)
  cp_json_length("${out}" count "text" "lines")
  if(count LESS 1)
    cp_fail("a page without a line (${out})")
  endif()
  set(text "")
  math(EXPR last "${count}-1")
  foreach(index RANGE 0 ${last})
    string(JSON line GET "${out}" "text" "lines" ${index})
    string(APPEND text "${line}\n")
  endforeach()
endmacro()

macro(cp_view_has expected label)
  string(FIND "${text}" "${expected}" position)
  if(position LESS 0)
    cp_fail("${label}: '${expected}' is not in the text:\n${text}")
  endif()
endmacro()

macro(cp_view_has_not unexpected label)
  string(FIND "${text}" "${unexpected}" position)
  if(NOT position LESS 0)
    cp_fail("${label}: '${unexpected}' is in the text:\n${text}")
  endif()
endmacro()

# Make a picture and check its file, size and hash.
function(cp_picture name width height hash)
  set(png "${base}/out/${name}.png")
  cp_view("${board}" --output "${png}" ${ARGN})
  cp_assert_eq("${res}" "0" "${name}: exit code (${out})")
  cp_json_assert_eq("${out}" "copperline.board-view.v1" "${name}: schema" "schema")
  cp_json_assert_on("${out}" "${name}: ok" "ok")
  cp_json_assert_eq("${out}" "${png}" "${name}: file" "picture" "file")
  cp_json_assert_eq("${out}" "${width}" "${name}: width" "picture" "width")
  cp_json_assert_eq("${out}" "${height}" "${name}: height" "picture" "height")
  file(SIZE "${png}" size)
  cp_json_assert_eq("${out}" "${size}" "${name}: bytes" "picture" "bytes")
  # The PNG signature, the header, and the size in the header.
  file(READ "${png}" header LIMIT 26 HEX)
  math(EXPR sides "(${width} << 32) | ${height}" OUTPUT_FORMAT HEXADECIMAL)
  string(REGEX REPLACE "^0x" "0000000000000000" sides "${sides}")
  string(LENGTH "${sides}" length)
  math(EXPR start "${length}-16")
  string(SUBSTRING "${sides}" ${start} 16 sides)
  cp_assert_eq("${header}" "89504e470d0a1a0a0000000d49484452${sides}0802" "${name}: PNG header")
  cp_json_assert_eq("${out}" "${hash}" "${name}: hash of the picture" "picture" "hash")
  cp_view_page()
  cp_view_has("Picture: ${width} x ${height} pixels." "${name}")
  set(text "${text}" PARENT_SCOPE)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The complete board. The text has every object of the board file.
cp_picture(board 1024 790 "fnv1a64:42ca13a5a5295e8e")
cp_json_assert_eq("${out}" "inspect view" "operation" "operation")
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "board hash" "board" "hash")
cp_json_assert_type("${out}" "NULL" "the only page" "text" "next_line")
foreach(fact
    "Names on the picture: 3 parts, 8 pins, 3 nets.\n"
    "In the area: 3 parts, 8 pins, 4 tracks, 1 via, 2 zones.\n"
    "Board outline: 1 shape, box (99.95, 99.95) to (140.05, 130.05)"
    "Part R1 10k: top, at (108, 110), angle 0, 2 pins. Pins: 1 VIN (106.5, 110); 2 ~{OUT} (109.5, 110)"
    "Part U1 LDO: bottom, at (128, 112), angle 90, 4 pins. Pins: 1 ~{OUT} (126, 114); 2 GND (126, 112); 3 VIN (126, 110); 4 GND (130, 112)"
    "Part J1 CONN: top, at (106, 122), angle 0, 2 pins. Pins: 1 VIN (106, 122); 2 GND (108.54, 122)"
    "Net GND: 3 pins, 0 tracks, 0 vias, 2 zones in the area; 0 pins outside."
    "Track ~{OUT} F.Cu width 0.4: (109.5, 110) to (118, 110)"
    "Track ~{OUT} B.Cu width 0.4: (118, 110) to (122, 114)"
    "Track VIN F.Cu width 0.4: (106.5, 110) to (106, 122)"
    "Via ~{OUT} at (118, 110) size 1 hole 0.5 F.Cu to B.Cu"
    "Zone GND on B.Cu, box (107, 117) to (136, 128), filled\n"
    "Zone GND on F.Cu, box (112, 117) to (136, 128), not filled: only its outline is drawn\n")
  cp_view_has("${fact}" "board")
endforeach()

# The same request gives the same picture. A picture is never replaced.
cp_view("${board}" --output "${base}/out/again.png")
cp_assert_eq("${res}" "0" "the same picture again")
cp_assert_file_equal("${base}/out/board.png" "${base}/out/again.png" "the same picture again")
cp_view("${board}" --output "${base}/out/again.png" --part R1)
cp_expect_error("${res}" "${out}" 2 invalid_input destination_exists "an existing picture")
cp_assert_file_equal("${base}/out/board.png" "${base}/out/again.png" "the existing picture")

# A part on the bottom side is drawn from the bottom side.
cp_picture(part 1024 945 "fnv1a64:5c115a72cbedd8c7" --part U1)
cp_view_has("Bottom side over the other layers" "part")
cp_view_has("Subject: part U1." "part")
cp_view_has("In the area: 1 part, 4 pins" "part")
cp_view_has_not("Part R1" "part")

# A net shows all its objects. The subject is before the other objects.
cp_picture(net 1024 561 "fnv1a64:50d931ba8841b241" --net "~{OUT}")
cp_view_has("Subject: net ~{OUT}. Other objects are dim." "net")
cp_view_has("All pins of this net: R1.2 U1.1" "net")
string(FIND "${text}" "Net ~{OUT}:" subject)
string(FIND "${text}" "Net VIN:" other)
if(NOT subject LESS other)
  cp_fail("the subject is not before the other nets:\n${text}")
endif()

# An area shows only its objects.
cp_picture(area 1024 528 "fnv1a64:e244aae475fd4229" --area "104,107,12,6")
cp_view_has("Board area: x 104 to 116 mm, y 107 to 113 mm." "area")
cp_view_has("In the area: 1 part, 2 pins, 2 tracks, 0 vias, 0 zones." "area")
cp_view_has("Net VIN: 1 pin, 1 track, 0 vias, 0 zones in the area; 2 pins outside." "area")
cp_view_has_not("Part U1" "area")

# A finding: its objects by UUID, with its message.
cp_picture(finding 1024 1014 "fnv1a64:32285493a0eec7e6" --object "59000000-0000-4000-8000-000000000020" --object "59000000-0000-4000-8000-000000000021"
  --note "Tracks are too near")
cp_view_has("Subject: Tracks are too near. Other objects are dim." "finding")
cp_view_has("Via ~{OUT} at (118, 110)" "finding")

# Select layers, a side and a size.
cp_picture(layer 640 495 "fnv1a64:e7c2aabfd2284875" --layers B.Cu --side bottom --size 640)
cp_view_has("Copper layers: B.Cu." "layer")
cp_view_has_not(" F.Cu width" "layer")

# Without an output there is a text but no picture file.
cp_view("${board}")
cp_assert_eq("${res}" "0" "only the text (${out})")
cp_json_assert_type("${out}" "NULL" "no picture file" "picture" "file")

# All pages together have each line one time.
file(READ "${board}" long)
string(FIND "${long}" "\t(embedded_fonts no)\n)" end REVERSE)
string(SUBSTRING "${long}" 0 ${end} long)
foreach(row RANGE 100 299)
  string(APPEND long "\t(segment\n\t\t(start 112 ${row}.5)\n\t\t(end 113 ${row}.5)\n\t\t(width 0.2)\n"
    "\t\t(layer \"F.Cu\")\n\t\t(net \"VIN\")\n\t\t(uuid \"59000000-0000-4000-9000-000000000${row}\")\n\t)\n")
endforeach()
file(WRITE "${base}/long.kicad_pcb" "${long}\t(embedded_fonts no)\n)\n")
set(next 1)
set(pages 0)
set(all "")
while(NOT next STREQUAL "" AND pages LESS 20)
  cp_view("${base}/long.kicad_pcb" --line ${next})
  cp_assert_eq("${res}" "0" "page from line ${next} (${out})")
  cp_json_assert_eq("${out}" "${next}" "first line of the page" "text" "first_line")
  cp_view_page()
  string(LENGTH "${text}" length)
  if(length GREATER 4096)
    cp_fail("a page has ${length} bytes")
  endif()
  string(APPEND all "${text}")
  math(EXPR following "${next}+${count}")
  cp_json_type(type error "${out}" "text" "next_line")
  if(type STREQUAL "NULL")
    cp_json_assert_eq("${out}" "${next}" "last page" "text" "first_line")
    math(EXPR total "${following}-1")
    cp_json_assert_eq("${out}" "${total}" "number of lines" "text" "total_lines")
    set(next "")
  else()
    cp_json_assert_eq("${out}" "${following}" "next page" "text" "next_line")
    set(next "${following}")
  endif()
  math(EXPR pages "${pages}+1")
endwhile()
if(NOT next STREQUAL "" OR pages LESS 3)
  cp_fail("${pages} pages, next line '${next}'")
endif()
foreach(row RANGE 100 299)
  string(REGEX MATCHALL "Track VIN F.Cu width 0.2: \\(112, ${row}.5\\) to \\(113, ${row}.5\\)\n" found "${all}")
  list(LENGTH found count)
  cp_assert_eq("${count}" "1" "track ${row} in the pages")
endforeach()

# Each wrong request gets its reason, and no file.
set(png "${base}/out/refused.png")
macro(cp_refused reason label)
  cp_view("${board}" --output "${png}" ${ARGN})
  cp_expect_error("${res}" "${out}" 2 invalid_input "${reason}" "${label}")
  cp_assert_absent("${png}" "${label}")
endmacro()
cp_refused(object_not_found "an unknown part" --part R9)
cp_refused(object_not_found "an unknown net" --net vin)
cp_refused(object_not_found "an unknown object" --object 59000000-0000-4000-8000-999999999999)
cp_refused(invalid_layer "an unknown layer" --layers In1.Cu)
cp_refused(invalid_layer "a layer without copper" --layers F.Mask)
cp_refused(usage "two subjects" --part R1 --net VIN)
cp_refused(usage "a note without an object" --note text)
cp_refused(usage "a repeated option" --part R1 --part R1)
cp_refused(usage "a missing value" --part)
cp_refused(usage "an unknown option" --zoom 2)
cp_refused(usage "a small size" --size 399)
cp_refused(usage "a large size" --size 1281)
cp_refused(usage "a size that is not a number" --size 1e3)
cp_refused(usage "an area with three numbers" --area 1,2,3)
cp_refused(usage "an area without a width" --area 1,2,0,4)
cp_refused(usage "a wrong side" --side left)
cp_refused(usage "line 0" --line 0)
cp_view("${board}" --output "${base}/missing/new.png")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "a missing directory")
cp_view("${base}/in/none.kicad_pcb")
cp_assert_eq("${res}" "2" "a missing board (${out})")
cp_json_assert_off("${out}" "a missing board" "ok")

cp_snapshot("${base}/in" after)
cp_assert_unchanged("${before}" "${after}" "the board file")
message(STATUS "PASS installed_view")
