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
cp_picture(board 1024 790 "fnv1a64:9a9cb7427decd3bf")
cp_json_assert_eq("${out}" "inspect view" "operation" "operation")
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "board hash" "board" "hash")
cp_json_assert_type("${out}" "NULL" "the only page" "text" "next_line")
foreach(fact
    "Names on the picture: 4 parts, 9 pins, 3 nets. Without a name: 1 pin. A smaller area has space for more names.\n"
    "In the area: 4 parts, 10 pins, 4 tracks, 1 via, 2 zones, 0 copper shapes.\n"
    "Board outline: rectangle (100, 100) to (140, 130)\n"
    "Part R1 10k: top, at (108, 110), angle 0, box (105.8, 109.1) to (110.2, 110.9), 2 pins. Pins: 1 VIN (106.5, 110); 2 ~{OUT} (109.5, 110)\n"
    "Part U1 LDO: bottom, at (128, 112), angle 90, box (125.2, 109.5) to (130.8, 114.5), 4 pins. Pins: 1 ~{OUT} (126, 114); 2 GND (126, 112); 3 VIN (126, 110); 4 GND (130, 112)\n"
    "Part J1 CONN: top, at (106, 122), angle 0, box (105, 121) to (109.54, 123), 2 pins. Pins: 1 VIN (106, 122); 2 GND (108.54, 122)\n"
    "Part R2 0R: top, at (134, 122), angle 30, box "
    "Net GND: 4 pins, 0 tracks, 0 vias, 2 zones on the picture; 0 other pins.\n"
    "Track ~{OUT} F.Cu width 0.4: (109.5, 110) to (118, 110)\n"
    "Track ~{OUT} B.Cu width 0.4: (118, 110) to (122, 114)\n"
    "Track ~{OUT} B.Cu width 0.4: (122, 114) to (126, 114)\n"
    "Track VIN F.Cu width 0.4: (106.5, 110) to (106, 122)\n"
    "Via ~{OUT} at (118, 110) size 1 hole 0.5 F.Cu to B.Cu\n"
    "Zone GND on B.Cu; filled; outline rectangle (107, 117) to (136, 128)\n"
    "Zone GND on F.Cu; no filled copper on F.Cu, so the picture has its outline; outline rectangle (112, 117) to (136, 128)\n")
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
cp_picture(part 1024 945 "fnv1a64:67169f531acec582" --part U1)
cp_view_has("Bottom side over the other layers" "part")
cp_view_has("Subject: part U1." "part")
cp_view_has("In the area: 1 part, 4 pins" "part")
cp_view_has("Pads of U1, 1 to 3: rectangle 1 x 1.6, angle 90, on B.Cu\n" "part")
cp_view_has("Pads of U1, 4: oval 3.6 x 1.6, angle 90, on B.Cu\n" "part")
cp_view_has_not("Part R1" "part")

# A part with an angle. Each platform must make the same picture.
cp_picture(turned 1024 849 "fnv1a64:5cb81d60c47bf3d7" --part R2)
cp_view_has("Pads of R2, 1: round rectangle 1.4 x 1.8, corner radius 0.35, angle 52.5, on F.Cu\n" "turned")

# A net shows all its objects. The subject is before the other objects.
cp_picture(net 1024 561 "fnv1a64:da63cbff2b220ab9" --net "~{OUT}")
cp_view_has("Subject: net ~{OUT}. Other objects are dim." "net")
cp_view_has("All pins of this net: R1.2 U1.1" "net")
string(FIND "${text}" "Net ~{OUT}:" subject)
string(FIND "${text}" "Net VIN:" other)
if(NOT subject LESS other)
  cp_fail("the subject is not before the other nets:\n${text}")
endif()

# An area shows only its objects.
cp_picture(area 1024 528 "fnv1a64:18660f3d9e9fd5bc" --area "104,107,12,6")
cp_view_has("Board area: x 104 to 116 mm, y 107 to 113 mm." "area")
cp_view_has("In the area: 1 part, 2 pins, 2 tracks, 0 vias, 0 zones, 0 copper shapes." "area")
cp_view_has("Net VIN: 1 pin, 1 track, 0 vias, 0 zones on the picture; 3 other pins." "area")
cp_view_has_not("Part U1" "area")
cp_view("${board}" --area "105,115,10,10")
cp_view_page()
cp_view_has("Copper of zone GND on B.Cu: 64 % of this area (4 x 4 cells from the top left, in %: 4 20 20 20 / 20 100 100 100 / 20 100 100 100 / 20 100 100 100)\n" "cells")

# A finding: its objects by UUID, with its message.
cp_picture(finding 1024 1014 "fnv1a64:1a4779feb1a2cf58" --object "59000000-0000-4000-8000-000000000020" --object "59000000-0000-4000-8000-000000000021"
  --note "Tracks are too near")
cp_view_has("Subject: Tracks are too near. Other objects are dim." "finding")
cp_view_has("Via ~{OUT} at (118, 110)" "finding")

# Select layers, a side and a size.
cp_picture(layer 640 495 "fnv1a64:1ba220e76f6901f0" --layers B.Cu --side bottom --size 640)
cp_view_has("Copper layers: B.Cu." "layer")
cp_view_has_not(" F.Cu width" "layer")

# Without an output there is a text but no picture file.
cp_view("${board}")
cp_assert_eq("${res}" "0" "only the text (${out})")
cp_json_assert_type("${out}" "NULL" "no picture file" "picture")

# All pages together have each line one time.
file(READ "${board}" long)
string(FIND "${long}" "\t(embedded_fonts no)\n)" end REVERSE)
string(SUBSTRING "${long}" 0 ${end} long)
foreach(row RANGE 100 299)
  string(APPEND long "\t(segment\n\t\t(start 112 101.${row}5)\n\t\t(end 113 101.${row}5)\n\t\t(width 0.2)\n"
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
  if(length GREATER 2400)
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
  string(REGEX MATCHALL "Track VIN F.Cu width 0.2: \\(112, 101.${row}5\\) to \\(113, 101.${row}5\\)\n" found "${all}")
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
cp_refused(usage "a line after the last line" --line 21)
cp_refused(usage "an area at the limit" --area 2147.483637,0,1,1)
cp_refused(usage "an area with a length outside the limit" --area 0,0,99999,1)
string(REPEAT "1" 40 digits)
cp_refused(usage "an area with a long text" --area "1.${digits},1.${digits},1.${digits},1.${digits}")
cp_view("${board}" --output "${base}/missing/new.png")
cp_expect_error("${res}" "${out}" 2 invalid_input invalid_destination "a missing directory")
# A path that is not possible is not an existing file. On Windows, each command
# refuses other letters before it reads the options.
file(GLOB before_letters RELATIVE "${base}/out" "${base}/out/*")
# There, CMake cannot start a command with the byte 233, which is not valid UTF-8.
# But the C runtime makes this byte from the first letter in the code page 1252.
# The second letter is not in this code page.
set(reason invalid_destination)
set(letters "195 169" "208 150" "233")
if(CMAKE_HOST_WIN32)
  set(reason usage)
  set(letters "195 169" "208 150")
endif()
foreach(bytes IN LISTS letters)
  string(REPLACE " " ";" bytes "${bytes}")
  string(ASCII ${bytes} letter)
  cp_view("${board}" --output "${base}/out/${letter}.png")
  cp_expect_error("${res}" "${out}" 2 invalid_input "${reason}" "a path with other letters")
  if(CMAKE_HOST_WIN32)
    # Another wrong option also gives usage.
    cp_json_assert_match("${out}" "ASCII characters only" "a path with other letters: message"
      "error" "message")
  endif()
endforeach()
file(GLOB pictures RELATIVE "${base}/out" "${base}/out/*")
cp_assert_eq("${pictures}" "${before_letters}" "no picture for a path with other letters")
cp_view("${base}/in/none.kicad_pcb")
cp_assert_eq("${res}" "2" "a missing board (${out})")
cp_json_assert_off("${out}" "a missing board" "ok")

# The text of this board needs too much work: 1,500 pads of one part lose copper
# on eight layers, and each search compares 45,000 tracks. No picture remains.
set(layers "")
set(tracks "")
foreach(index RANGE 1 8)
  math(EXPR number "2 * ${index} + 2")
  string(APPEND layers " (${number} \"In${index}.Cu\" signal)")
  string(APPEND tracks "(segment (start 0 60) (end 60 120) (width 0.2) (layer \"In${index}.Cu\") (net \"A\"))\n")
endforeach()
string(REPEAT "(segment (start 0 130) (end 0 130.1) (width 0.1) (layer \"F.Cu\") (net \"A\"))\n" 45000 many)
string(REPEAT "(pad \"1\" thru_hole circle (at 0 0) (size 0.6 0.6) (drill 0.3) (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))\n" 1500 pads)
file(MAKE_DIRECTORY "${base}/work")
file(WRITE "${base}/work/work.kicad_pcb"
  "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
  "(general (thickness 1.6)) (paper \"A4\")\n"
  "(layers (0 \"F.Cu\" signal)${layers} (2 \"B.Cu\" signal) (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n"
  "(setup (pad_to_mask_clearance 0))\n${tracks}${many}"
  "(footprint \"T:B\" (layer \"F.Cu\") (at 0 0)\n"
  "(property \"Reference\" \"U1\" (at 0 0 0) (layer \"F.SilkS\") (effects (font (size 1 1) (thickness 0.15))))\n"
  "${pads}))\n")
# The amount of work is always the same, but a sanitizer makes each step slower.
set(CP_RUN_TIMEOUT 300)
cp_view("${base}/work/work.kicad_pcb" --part U1 --output "${base}/out/work.png")
cp_expect_error("${res}" "${out}" 2 invalid_input limit_exceeded "too much work for the text")
unset(CP_RUN_TIMEOUT)
if(EXISTS "${base}/out/work.png")
  cp_fail("a picture remains after too much work")
endif()

cp_snapshot("${base}/in" after)
cp_assert_unchanged("${before}" "${after}" "the board file")
message(STATUS "PASS installed_view")
