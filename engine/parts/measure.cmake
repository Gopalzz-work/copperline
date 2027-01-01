# Measurement of a board for each layout obligation (#58).
copperline_part(measure
  SOURCES
    engine/src/measure.c
    engine/src/measure_account.c
    engine/src/measure_answer.c
    engine/src/measure_apart.c
    engine/src/measure_area.c
    engine/src/measure_bare.c
    engine/src/measure_beside.c
    engine/src/measure_box.c
    engine/src/measure_branch.c
    engine/src/measure_change.c
    engine/src/measure_copper.c
    engine/src/measure_cover.c
    engine/src/measure_critical.c
    engine/src/measure_crossing.c
    engine/src/measure_current.c
    engine/src/measure_current_fix.c
    engine/src/measure_decoupling.c
    engine/src/measure_density.c
    engine/src/measure_ends.c
    engine/src/measure_fan.c
    engine/src/measure_feedback.c
    engine/src/measure_fills.c
    engine/src/measure_fits.c
    engine/src/measure_fix.c
    engine/src/measure_general.c
    engine/src/measure_groundvia.c
    engine/src/measure_groups.c
    engine/src/measure_heat.c
    engine/src/measure_heat_contact.c
    engine/src/measure_heat_fix.c
    engine/src/measure_heat_pad.c
    engine/src/measure_holes.c
    engine/src/measure_hop.c
    engine/src/measure_hop_way.c
    engine/src/measure_impedance.c
    engine/src/measure_isolation.c
    engine/src/measure_isolation_bridge.c
    engine/src/measure_isolation_creepage.c
    engine/src/measure_isolation_known.c
    engine/src/measure_isolation_near.c
    engine/src/measure_isolation_over.c
    engine/src/measure_isolation_sides.c
    engine/src/measure_isolation_way.c
    engine/src/measure_join.c
    engine/src/measure_kept.c
    engine/src/measure_layers.c
    engine/src/measure_length.c
    engine/src/measure_levels.c
    engine/src/measure_line.c
    engine/src/measure_lines.c
    engine/src/measure_local.c
    engine/src/measure_loop.c
    engine/src/measure_loop_bounds.c
    engine/src/measure_loop_field.c
    engine/src/measure_loop_fix.c
    engine/src/measure_loop_least.c
    engine/src/measure_loop_most.c
    engine/src/measure_loop_planes.c
    engine/src/measure_loop_slot.c
    engine/src/measure_loop_way.c
    engine/src/measure_loose.c
    engine/src/measure_matching.c
    engine/src/measure_mechanics.c
    engine/src/measure_mechanics_access.c
    engine/src/measure_mechanics_area.c
    engine/src/measure_mechanics_height.c
    engine/src/measure_mechanics_polarity.c
    engine/src/measure_move.c
    engine/src/measure_narrow.c
    engine/src/measure_near.c
    engine/src/measure_neck.c
    engine/src/measure_object.c
    engine/src/measure_opens.c
    engine/src/measure_osc_away.c
    engine/src/measure_osc_place.c
    engine/src/measure_osc_plane.c
    engine/src/measure_osc_signal.c
    engine/src/measure_oscillator.c
    engine/src/measure_outline.c
    engine/src/measure_own.c
    engine/src/measure_pair.c
    engine/src/measure_pair_width.c
    engine/src/measure_part.c
    engine/src/measure_passage.c
    engine/src/measure_piece.c
    engine/src/measure_plane.c
    engine/src/measure_proof.c
    engine/src/measure_protection.c
    engine/src/measure_protection_branch.c
    engine/src/measure_protection_filter.c
    engine/src/measure_protection_fix.c
    engine/src/measure_protection_ground.c
    engine/src/measure_protection_path.c
    engine/src/measure_protection_route.c
    engine/src/measure_protection_touch.c
    engine/src/measure_protection_ways.c
    engine/src/measure_protection_width.c
    engine/src/measure_refs.c
    engine/src/measure_relief.c
    engine/src/measure_return.c
    engine/src/measure_rim.c
    engine/src/measure_ring.c
    engine/src/measure_room.c
    engine/src/measure_route.c
    engine/src/measure_section.c
    engine/src/measure_sections.c
    engine/src/measure_sense.c
    engine/src/measure_sense_between.c
    engine/src/measure_sense_copper.c
    engine/src/measure_sense_net.c
    engine/src/measure_sense_way.c
    engine/src/measure_series.c
    engine/src/measure_solid.c
    engine/src/measure_solid_size.c
    engine/src/measure_splits.c
    engine/src/measure_spread.c
    engine/src/measure_stack.c
    engine/src/measure_stackup.c
    engine/src/measure_stretch.c
    engine/src/measure_subject.c
    engine/src/measure_switching.c
    engine/src/measure_text.c
    engine/src/measure_thin.c
    engine/src/measure_trace.c
    engine/src/measure_trial.c
    engine/src/measure_trial_near.c
    engine/src/measure_triangle.c
    engine/src/measure_value.c
    engine/src/measure_via.c
    engine/src/measure_viaplace.c
    engine/src/measure_voltage_drop.c
    engine/src/measure_wall.c
    engine/src/measure_walls.c
    engine/src/measure_way.c
    engine/src/measure_window.c
    engine/src/measure_yard.c

  PROGRAM copperline-measure-tests
    FILES
      engine/tests/test_measure.c
      engine/tests/test_measure_account.c
      engine/tests/test_measure_base.c
      engine/tests/test_measure_critical.c
      engine/tests/test_measure_current.c
      engine/tests/test_measure_current_fix.c
      engine/tests/test_measure_current_random.c
      engine/tests/test_measure_current_tools.c
      engine/tests/test_measure_decoupling.c
      engine/tests/test_measure_density.c
      engine/tests/test_measure_doubles.c
      engine/tests/test_measure_doubts.c
      engine/tests/test_measure_dropped.c
      engine/tests/test_measure_fitted.c
      engine/tests/test_measure_left_out.c
      engine/tests/test_measure_planes.c
      engine/tests/test_measure_small_planes.c
      engine/tests/test_measure_sequence.c
      engine/tests/test_measure_zones.c
      engine/tests/test_measure_filled.c
      engine/tests/test_measure_series.c
      engine/tests/test_measure_exact.c
      engine/tests/test_measure_fixtures.c
      engine/tests/test_measure_hide.c
      engine/tests/test_measure_holes.c
      engine/tests/test_measure_edits.c
      engine/tests/test_measure_edits_layers.c
      engine/tests/test_measure_edits_stores.c
      engine/tests/test_measure_empty.c
      engine/tests/test_measure_fills.c
      engine/tests/test_measure_general.c
      engine/tests/test_measure_heat.c
      engine/tests/test_measure_heat_fix.c
      engine/tests/test_measure_heat_special.c
      engine/tests/test_measure_impedance.c
      engine/tests/test_measure_isolation.c
      engine/tests/test_measure_isolation_creepage.c
      engine/tests/test_measure_layers.c
      engine/tests/test_measure_kinds.c
      engine/tests/test_measure_known.c
      engine/tests/test_measure_less.c
      engine/tests/test_measure_boards.c
      engine/tests/test_measure_optional.c
      engine/tests/test_measure_library.c
      engine/tests/test_measure_search.c
      engine/tests/test_measure_loop.c
      engine/tests/test_measure_loop_area.c
      engine/tests/test_measure_loop_plane.c
      engine/tests/test_measure_matching.c
      engine/tests/test_measure_mechanics.c
      engine/tests/test_measure_mechanics_access.c
      engine/tests/test_measure_mechanics_marks.c
      engine/tests/test_measure_mechanics_yard.c
      engine/tests/test_measure_missing.c
      engine/tests/test_measure_order.c
      engine/tests/test_measure_oscillator.c
      engine/tests/test_measure_own.c
      engine/tests/test_measure_pair.c
      engine/tests/test_measure_protection.c
      engine/tests/test_measure_protection_area.c
      engine/tests/test_measure_protection_board.c
      engine/tests/test_measure_protection_filter.c
      engine/tests/test_measure_protection_fix.c
      engine/tests/test_measure_protection_ground.c
      engine/tests/test_measure_protection_path.c
      engine/tests/test_measure_return.c
      engine/tests/test_measure_ringless.c
      engine/tests/test_measure_room.c
      engine/tests/test_measure_same.c
      engine/tests/test_measure_samples.c
      engine/tests/test_measure_sense.c
      engine/tests/test_measure_shapes.c
      engine/tests/test_measure_speed.c
      engine/tests/test_measure_stackup.c
      engine/tests/test_measure_switching.c
      engine/tests/test_measure_trial.c
      engine/tests/test_measure_unknown.c
      engine/tests/test_measure_usual.c
      engine/tests/test_measure_necks.c
      engine/tests/test_measure_touch.c
      engine/tests/test_measure_ways.c
      engine/tests/test_measure_valid.c
      engine/tests/test_measure_value.c
      engine/tests/test_measure_voltage_drop.c
      engine/tests/test_measure_worst.c
      engine/tests/measure_all.c
      engine/tests/measure_all_any.c
      engine/tests/measure_all_board.c
      engine/tests/measure_all_cells.c
      engine/tests/measure_all_more.c
      engine/tests/measure_all_zones.c
      engine/tests/measure_changes.c
      engine/tests/measure_truth.c
      engine/tests/measure_testing.c
      engine/tests/board_index_helpers.c

  PROGRAM copperline-measure-kicad-tool
    FILES
      engine/tests/measure_kicad_arc.c
      engine/tests/measure_kicad_boards.c
      engine/tests/measure_kicad_draw.c
      engine/tests/measure_kicad_fills.c
      engine/tests/measure_kicad_pair.c
      engine/tests/measure_kicad_plan.c
      engine/tests/measure_kicad_power.c
      engine/tests/measure_kicad_rules.c
      engine/tests/measure_kicad_shape.c
      engine/tests/measure_kicad_sides.c
      engine/tests/measure_kicad_tool.c
      engine/tests/measure_kicad_value.c
      engine/tests/measure_kicad_verdict.c
      engine/tests/measure_testing.c
      engine/tests/board_index_helpers.c

  CASE unit_measure_loop
    RUN copperline-measure-tests
    ARGS "loop" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_value
    RUN copperline-measure-tests
    ARGS "value" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_critical
    RUN copperline-measure-tests
    ARGS "critical" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_current
    RUN copperline-measure-tests
    ARGS "current" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_heat
    RUN copperline-measure-tests
    ARGS "heat" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_protection
    RUN copperline-measure-tests
    ARGS "protection" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_isolation
    RUN copperline-measure-tests
    ARGS "isolation" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_sense
    RUN copperline-measure-tests
    ARGS "sense" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_mechanics
    RUN copperline-measure-tests
    ARGS "mechanics" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_general
    RUN copperline-measure-tests
    ARGS "general" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_decoupling
    RUN copperline-measure-tests
    ARGS "decoupling" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_own
    RUN copperline-measure-tests
    ARGS "own" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_switching
    RUN copperline-measure-tests
    ARGS "switching" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_feedback
    RUN copperline-measure-tests
    ARGS "feedback" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_feedback_more
    RUN copperline-measure-tests
    ARGS "feedback_more" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_oscillator
    RUN copperline-measure-tests
    ARGS "oscillator" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_matching
    RUN copperline-measure-tests
    ARGS "matching" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_pair
    RUN copperline-measure-tests
    ARGS "pair" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_impedance
    RUN copperline-measure-tests
    ARGS "impedance" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_return
    RUN copperline-measure-tests
    ARGS "return" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_stackup
    RUN copperline-measure-tests
    ARGS "stackup" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_empty
    RUN copperline-measure-tests
    ARGS "empty" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_empty_kinds
    RUN copperline-measure-tests
    ARGS "empty_kinds" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_missing
    RUN copperline-measure-tests
    ARGS "missing" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_missing_two_layers
    RUN copperline-measure-tests
    ARGS "missing_two_layers" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_account
    RUN copperline-measure-tests
    ARGS "account" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_worst
    RUN copperline-measure-tests
    ARGS "worst" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_samples
    RUN copperline-measure-tests
    ARGS "samples" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_samples_more
    RUN copperline-measure-tests
    ARGS "samples_more" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_less
    RUN copperline-measure-tests
    ARGS "less" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_same
    RUN copperline-measure-tests
    ARGS "same" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_unknown
    RUN copperline-measure-tests
    ARGS "unknown" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_known
    RUN copperline-measure-tests
    ARGS "known" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_dropped
    RUN copperline-measure-tests
    ARGS "dropped" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_1
    RUN copperline-measure-tests
    ARGS "hide_1" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_2
    RUN copperline-measure-tests
    ARGS "hide_2" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_3
    RUN copperline-measure-tests
    ARGS "hide_3" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_4
    RUN copperline-measure-tests
    ARGS "hide_4" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_5
    RUN copperline-measure-tests
    ARGS "hide_5" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_6
    RUN copperline-measure-tests
    ARGS "hide_6" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_7
    RUN copperline-measure-tests
    ARGS "hide_7" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_8
    RUN copperline-measure-tests
    ARGS "hide_8" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_hide_9
    RUN copperline-measure-tests
    ARGS "hide_9" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fitted_1
    RUN copperline-measure-tests
    ARGS "fitted_1" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fitted_2
    RUN copperline-measure-tests
    ARGS "fitted_2" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fitted_3
    RUN copperline-measure-tests
    ARGS "fitted_3" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fitted_4
    RUN copperline-measure-tests
    ARGS "fitted_4" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_doubts
    RUN copperline-measure-tests
    ARGS "doubts" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_holes
    RUN copperline-measure-tests
    ARGS "holes" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_left_out
    RUN copperline-measure-tests
    ARGS "left_out" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_planes_1
    RUN copperline-measure-tests
    ARGS "planes_1" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_planes_2
    RUN copperline-measure-tests
    ARGS "planes_2" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_filled_1
    RUN copperline-measure-tests
    ARGS "filled_1" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_filled_2
    RUN copperline-measure-tests
    ARGS "filled_2" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_filled_3
    RUN copperline-measure-tests
    ARGS "filled_3" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_usual
    RUN copperline-measure-tests
    ARGS "usual" "@WORK@/board.kicad_pcb"
    TIMEOUT 60
  CASE unit_measure_necks
    RUN copperline-measure-tests
    ARGS "necks" "@WORK@/board.kicad_pcb"
    TIMEOUT 60
  CASE unit_measure_touch
    RUN copperline-measure-tests
    ARGS "touch" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_ways
    RUN copperline-measure-tests
    ARGS "ways" "@WORK@/board.kicad_pcb"
    TIMEOUT 60
  CASE unit_measure_zones
    RUN copperline-measure-tests
    ARGS "zones" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_exact
    RUN copperline-measure-tests
    ARGS "exact" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_series
    RUN copperline-measure-tests
    ARGS "series" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_sequence
    RUN copperline-measure-tests
    ARGS "sequence" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_far_1
    RUN copperline-measure-tests
    ARGS "far_1" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_far_2
    RUN copperline-measure-tests
    ARGS "far_2" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_boards
    RUN copperline-measure-tests
    ARGS "boards" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_kinds
    RUN copperline-measure-tests
    ARGS "kinds" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_library
    RUN copperline-measure-tests
    ARGS "library" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_search
    RUN copperline-measure-tests
    ARGS "search" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_shapes
    RUN copperline-measure-tests
    ARGS "shapes" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_doubles
    RUN copperline-measure-tests
    ARGS "doubles" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_order
    RUN copperline-measure-tests
    ARGS "order" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_triangles
    RUN copperline-measure-tests
    ARGS "triangles" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_current_random
    RUN copperline-measure-tests
    ARGS "current_random" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_voltage_drop
    RUN copperline-measure-tests
    ARGS "voltage_drop" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_voltage_branch
    RUN copperline-measure-tests
    ARGS "voltage_branch" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_voltage_nets
    RUN copperline-measure-tests
    ARGS "voltage_nets" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_voltage_pour
    RUN copperline-measure-tests
    ARGS "voltage_pour" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_voltage_none
    RUN copperline-measure-tests
    ARGS "voltage_none" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits
    RUN copperline-measure-tests
    ARGS "edits" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_more
    RUN copperline-measure-tests
    ARGS "edits_more" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_again
    RUN copperline-measure-tests
    ARGS "edits_again" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_drop
    RUN copperline-measure-tests
    ARGS "edits_drop" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_fix
    RUN copperline-measure-tests
    ARGS "edits_fix" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_memory
    RUN copperline-measure-tests
    ARGS "edits_memory" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_edits_stores
    RUN copperline-measure-tests
    ARGS "edits_stores" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_base
    RUN copperline-measure-tests
    ARGS "base" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fix
    RUN copperline-measure-tests
    ARGS "fix" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_speed
    RUN copperline-measure-tests
    ARGS "speed" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_speed_nets
    RUN copperline-measure-tests
    ARGS "speed_nets" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_fixtures
    RUN copperline-measure-tests
    ARGS "fixtures" "@WORK@/board.kicad_pcb" "@SOURCE_DIR@/fixtures/measure"
    TIMEOUT 60
  CASE unit_measure_valid
    RUN copperline-measure-tests
    ARGS "valid" "@WORK@/board.kicad_pcb" "@SOURCE_DIR@/fixtures/boards"
    TIMEOUT 120
  CASE unit_measure_valid_more
    RUN copperline-measure-tests
    ARGS "valid_more" "@WORK@/board.kicad_pcb" "@SOURCE_DIR@/fixtures/boards"
    TIMEOUT 120
  CASE unit_measure_valid_rest
    RUN copperline-measure-tests
    ARGS "valid_rest" "@WORK@/board.kicad_pcb"
    TIMEOUT 120
  CASE unit_measure_valid_drop
    RUN copperline-measure-tests
    ARGS "valid_drop" "@WORK@/board.kicad_pcb" "@SOURCE_DIR@/fixtures/boards"
    TIMEOUT 120
  CASE installed_measure_kicad_routes
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=routes"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_walls
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=walls"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_pairs
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=pairs"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_sides
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=sides"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_power
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=power"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_fills
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=fills"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_parts
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=parts"
    REAL_KICAD
    TIMEOUT 120
  CASE installed_measure_kicad_fixtures
    SCRIPT engine/tests/case_measure_real_kicad.cmake
    DEFINES "TOOL=$<TARGET_FILE:copperline-measure-kicad-tool>" "PART=fixtures"
    REAL_KICAD
    TIMEOUT 120
)
