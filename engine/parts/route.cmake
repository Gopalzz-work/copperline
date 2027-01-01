# The local router: tracks and vias for one net on a crowded board (#66).
copperline_part(route
  SOURCES
    engine/src/route.c
    engine/src/route_board.c
    engine/src/route_board_check.c
    engine/src/route_board_contact.c
    engine/src/route_board_mask.c
    engine/src/route_board_net.c
    engine/src/route_board_object.c
    engine/src/route_board_ring.c
    engine/src/route_board_arc.c
    engine/src/route_check.c
    engine/src/route_flood.c
    engine/src/route_grid.c
    engine/src/route_input.c
    engine/src/route_link.c
    engine/src/route_move.c
    engine/src/route_move_facts.c
    engine/src/route_move_out.c
    engine/src/route_move_request.c
    engine/src/route_move_zone.c
    engine/src/route_own.c
    engine/src/route_pairs.c
    engine/src/route_path.c
    engine/src/route_record.c
    engine/src/route_rest.c
    engine/src/route_search.c
    engine/src/route_space.c
    engine/src/route_strips.c
    engine/src/route_try.c
    engine/src/route_view.c
    engine/src/route_why.c

  PROGRAM copperline-route-tests
    FILES
      engine/tests/test_route.c
      engine/tests/test_route_again.c
      engine/tests/test_route_check.c
      engine/tests/test_route_ends.c
      engine/tests/test_route_failed.c
      engine/tests/test_route_inner.c
      engine/tests/test_route_lists.c
      engine/tests/test_route_narrow.c
      engine/tests/test_route_random.c
      engine/tests/test_route_sizes.c
      engine/tests/test_route_speed.c
      engine/tests/route_testing.c

  PROGRAM copperline-route-board-tests
    FILES
      engine/tests/test_route_board.c
      engine/tests/test_route_answer.c
      engine/tests/test_route_pairs.c
      engine/tests/test_route_panel.c
      engine/tests/route_board_file.c
      engine/tests/route_board_testing.c

  PROGRAM copperline-route-own-tests
    FILES
      engine/tests/test_route_own.c
      engine/tests/test_route_move.c
      engine/tests/test_route_move_zone.c
      engine/tests/test_route_record.c
      engine/tests/test_route_view.c
      engine/tests/route_own_testing.c
      engine/tests/route_own_project.c
      engine/tests/route_board_testing.c

  CASE unit_route_own
    RUN copperline-route-own-tests
    ARGS "own"
    TIMEOUT 60
  CASE unit_route_moves
    RUN copperline-route-own-tests
    ARGS "moves"
    TIMEOUT 240
  CASE unit_route_moves_answers
    RUN copperline-route-own-tests
    ARGS "answers"
    TIMEOUT 240
  CASE unit_route_moves_chains
    RUN copperline-route-own-tests
    ARGS "chains"
    TIMEOUT 240
  CASE unit_route_moves_counts
    RUN copperline-route-own-tests
    ARGS "counts"
    TIMEOUT 240
  CASE unit_route_moves_cuts
    RUN copperline-route-own-tests
    ARGS "cuts"
    TIMEOUT 240
  CASE unit_route_moves_limits
    RUN copperline-route-own-tests
    ARGS "limits"
    TIMEOUT 240
  CASE unit_route_moves_random
    RUN copperline-route-own-tests
    ARGS "random"
    TIMEOUT 240
  CASE unit_route_moves_random_more
    RUN copperline-route-own-tests
    ARGS "random_more"
    TIMEOUT 240
  CASE unit_route_moves_requests
    RUN copperline-route-own-tests
    ARGS "requests"
    TIMEOUT 240
  CASE unit_route_moves_zones
    RUN copperline-route-own-tests
    ARGS "zones"
    TIMEOUT 240
  CASE unit_route_moves_zones_through
    RUN copperline-route-own-tests
    ARGS "zones_through"
    TIMEOUT 240
  CASE unit_route
    RUN copperline-route-tests
    ARGS "cases"
    TIMEOUT 60
  CASE unit_route_again
    RUN copperline-route-tests
    ARGS "again"
    TIMEOUT 60
  CASE unit_route_around
    RUN copperline-route-tests
    ARGS "around"
    TIMEOUT 120
  CASE unit_route_answers
    RUN copperline-route-board-tests
    ARGS "answers"
    TIMEOUT 120
  CASE unit_route_board
    RUN copperline-route-board-tests
    TIMEOUT 120
  CASE unit_route_pairs
    RUN copperline-route-board-tests
    ARGS "pairs"
    TIMEOUT 60
  CASE unit_route_panel
    RUN copperline-route-board-tests
    ARGS "panel"
    TIMEOUT 120
  CASE unit_route_check
    RUN copperline-route-tests
    ARGS "check"
    TIMEOUT 60
  CASE unit_route_ends
    RUN copperline-route-tests
    ARGS "ends"
    TIMEOUT 60
  CASE unit_route_failed
    RUN copperline-route-tests
    ARGS "failed"
    TIMEOUT 120
  CASE unit_route_inner
    RUN copperline-route-tests
    ARGS "inner"
    TIMEOUT 60
  CASE unit_route_lists
    RUN copperline-route-tests
    ARGS "lists" "2650" "2850"
    TIMEOUT 120
  CASE unit_route_mirror
    RUN copperline-route-tests
    ARGS "mirror"
    TIMEOUT 120
  CASE unit_route_narrow
    RUN copperline-route-tests
    ARGS "narrow"
    TIMEOUT 120
  CASE unit_route_random
    RUN copperline-route-tests
    ARGS "random" "1" "100"
    TIMEOUT 120
  CASE unit_route_same
    RUN copperline-route-tests
    ARGS "same"
    TIMEOUT 60
  CASE unit_route_sizes
    RUN copperline-route-tests
    ARGS "sizes"
    TIMEOUT 60
  CASE unit_route_speed
    RUN copperline-route-tests
    ARGS "speed"
    TIMEOUT 60
  CASE installed_route_save
    SCRIPT engine/tests/case_route_save.cmake
    DEFINES "ROUTER=$<TARGET_FILE:copperline-route-own-tests>"
    TIMEOUT 120
  CASE installed_route_moves_real_kicad
    SCRIPT engine/tests/case_route_moves_real_kicad.cmake
    DEFINES "ROUTER=$<TARGET_FILE:copperline-route-own-tests>"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_route_real_kicad
    SCRIPT engine/tests/case_route_real_kicad.cmake
    DEFINES "ROUTER=$<TARGET_FILE:copperline-route-board-tests>"
    REAL_KICAD
    TIMEOUT 300
  CASE unit_route_work
    RUN copperline-route-tests
    ARGS "work"
    TIMEOUT 120
  FUZZ route-record
    FILES engine/tests/fuzz_route_record.c
    FUNCTION cp_fuzz_route_record
)
