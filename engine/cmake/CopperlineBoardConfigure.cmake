# Every profiles/kicad-*-board.json file adds one readable board format.
include("${CMAKE_CURRENT_LIST_DIR}/CopperlineBoardFormat.cmake")
set(COPPERLINE_BOARD_FORMATS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/profiles" CACHE PATH
  "Directory with the kicad-*-board.json board format data")
copperline_load_board_formats("${COPPERLINE_BOARD_FORMATS_DIR}"
  COPPERLINE_BOARD_FORMATS COPPERLINE_BOARD_FORMAT_FILES
  "${CMAKE_CURRENT_BINARY_DIR}/generated/copperline_board_formats.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${COPPERLINE_BOARD_FORMAT_FILES})
message(STATUS "KiCad board formats: ${COPPERLINE_BOARD_FORMATS}")
