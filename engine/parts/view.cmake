# Pictures of a board with the same facts as text (#59).
copperline_part(view
  SOURCES
    engine/src/png_write.c
    engine/src/view_board.c
    engine/src/view_canvas.c
    engine/src/view_cli.c
    engine/src/view_cover.c
    engine/src/view_draw.c
    engine/src/view_facts.c
    engine/src/view_frame.c
    engine/src/view_label.c
    engine/src/view_names.c
    engine/src/view_object.c
    engine/src/view_report.c
    engine/src/view_ring.c
    engine/src/view_say.c
    engine/src/view_scene.c
    engine/src/view_text.c
    engine/src/view_touch.c

  COMMAND inspect
    HEADER engine/src/view_cli.h
    HANDLER cp_view_cli_run
    ACCEPTS cp_view_cli_accepts
    USAGE
      "inspect view <board.kicad_pcb> [--output <new.png>] [--layers LIST] [--side top|bottom] [--size PIXELS] [--line NUMBER]"
      "inspect view <board.kicad_pcb> --part REF | --net NAME | --area RECTANGLE | --object UUID [--note TEXT]"

  FUZZ view
    FILES engine/tests/fuzz_view.c
    FUNCTION cp_fuzz_view

  PROGRAM copperline-view-tests
    FILES engine/tests/test_view.c
  PROGRAM copperline-view-board-tests
    FILES engine/tests/test_view_board.c

  CASE unit_view
    RUN copperline-view-tests
    TIMEOUT 60
  CASE unit_view_board
    RUN copperline-view-board-tests
    ARGS "@WORK@"
    TIMEOUT 120
  CASE installed_view
    SCRIPT engine/tests/case_view.cmake
    TIMEOUT 120
)
