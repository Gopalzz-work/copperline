# The local router: tracks and vias for one net on a crowded board (#66).
copperline_part(route
  SOURCES
    engine/src/route.c
    engine/src/route_check.c
    engine/src/route_flood.c
    engine/src/route_grid.c
    engine/src/route_input.c
    engine/src/route_link.c
    engine/src/route_pairs.c
    engine/src/route_path.c
    engine/src/route_rest.c
    engine/src/route_search.c
    engine/src/route_space.c
    engine/src/route_try.c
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
)
