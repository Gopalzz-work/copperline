# Measurement of a board for each layout obligation (#58).
copperline_part(measure
  SOURCES
    engine/src/measure.c
    engine/src/measure_answer.c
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
    engine/src/measure_fix.c
    engine/src/measure_general.c
    engine/src/measure_groundvia.c
    engine/src/measure_groups.c
    engine/src/measure_heat.c
    engine/src/measure_heat_contact.c
    engine/src/measure_heat_fix.c
    engine/src/measure_heat_pad.c
    engine/src/measure_hop.c
    engine/src/measure_impedance.c
    engine/src/measure_isolation.c
    engine/src/measure_isolation_bridge.c
    engine/src/measure_isolation_creepage.c
    engine/src/measure_isolation_over.c
    engine/src/measure_isolation_sides.c
    engine/src/measure_isolation_way.c
    engine/src/measure_join.c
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
    engine/src/measure_protection.c
    engine/src/measure_protection_branch.c
    engine/src/measure_protection_filter.c
    engine/src/measure_protection_fix.c
    engine/src/measure_protection_ground.c
    engine/src/measure_protection_path.c
    engine/src/measure_protection_route.c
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
    engine/src/measure_solid.c
    engine/src/measure_solid_size.c
    engine/src/measure_splits.c
    engine/src/measure_stack.c
    engine/src/measure_stackup.c
    engine/src/measure_stretch.c
    engine/src/measure_subject.c
    engine/src/measure_switching.c
    engine/src/measure_text.c
    engine/src/measure_thin.c
    engine/src/measure_trace.c
    engine/src/measure_trial.c
    engine/src/measure_triangle.c
    engine/src/measure_value.c
    engine/src/measure_via.c
    engine/src/measure_viaplace.c
    engine/src/measure_voltage_drop.c
    engine/src/measure_wall.c
    engine/src/measure_walls.c
    engine/src/measure_way.c
    engine/src/measure_yard.c

  PROGRAM copperline-measure-tests
    FILES
      engine/tests/test_measure.c
      engine/tests/test_measure_base.c
      engine/tests/test_measure_critical.c
      engine/tests/test_measure_current.c
      engine/tests/test_measure_current_fix.c
      engine/tests/test_measure_current_random.c
      engine/tests/test_measure_current_tools.c
      engine/tests/test_measure_decoupling.c
      engine/tests/test_measure_density.c
      engine/tests/test_measure_general.c
      engine/tests/test_measure_heat.c
      engine/tests/test_measure_heat_fix.c
      engine/tests/test_measure_heat_special.c
      engine/tests/test_measure_impedance.c
      engine/tests/test_measure_isolation.c
      engine/tests/test_measure_isolation_creepage.c
      engine/tests/test_measure_layers.c
      engine/tests/test_measure_loop.c
      engine/tests/test_measure_matching.c
      engine/tests/test_measure_mechanics.c
      engine/tests/test_measure_mechanics_access.c
      engine/tests/test_measure_mechanics_marks.c
      engine/tests/test_measure_mechanics_yard.c
      engine/tests/test_measure_oscillator.c
      engine/tests/test_measure_own.c
      engine/tests/test_measure_pair.c
      engine/tests/test_measure_protection.c
      engine/tests/test_measure_protection_board.c
      engine/tests/test_measure_protection_filter.c
      engine/tests/test_measure_protection_ground.c
      engine/tests/test_measure_return.c
      engine/tests/test_measure_sense.c
      engine/tests/test_measure_speed.c
      engine/tests/test_measure_stackup.c
      engine/tests/test_measure_switching.c
      engine/tests/test_measure_trial.c
      engine/tests/test_measure_value.c
      engine/tests/test_measure_voltage_drop.c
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
)
