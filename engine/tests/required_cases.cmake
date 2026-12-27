# Mandatory production CTest cases for the owned engine.
# POSIX and Windows hosts add their platform-specific cases.
set(CP_MANDATORY_CASES_COMMON
  production_install
  production_cleanup
  unit_path_join
  json_scan_unit
  circuit_json_focused
  circuit_json_inspect
  circuit_builder_contract
  unit_json_scan
  unit_requirements
  unit_requirements_json
  unit_requirements_operation
  unit_requirements_cli
  unit_requirements_fixtures
  unit_requirements_operation_fixtures
  unit_profile_data
  fuzz_replay
  unit_coverage_gate
  unit_junit_check
  unit_qualification_gate
  unit_workflow_policy
  unit_script_policy
  unit_test_parts
  unit_cmake_config
  unit_cmake_multi
  unit_cmake_roots
  unit_cmake_programs
  installed_qualification
  installed_inspect_synthetic
  installed_circuit_json
  installed_tested_builds
  installed_input_preservation
  installed_s6_missing_cli
  installed_s6_unsupported_version
  installed_s6_missing_symbols
  installed_s6_missing_footprints
  installed_s6_unreadable_libraries
  installed_k1_recorded_selection
  installed_k1_recorded_missing
  installed_k1_ambiguous
  installed_invalid_input
  installed_limits
  installed_image_size
  installed_unsupported_format
  installed_timeout
  installed_external_tool_failure
  installed_subprocess_capture
  installed_temp_confinement
  installed_settings
  installed_roundtrip_synthetic
  installed_roundtrip_upgrade_synthetic
  installed_roundtrip_shared_sheets
  installed_unicode_texts
  installed_roundtrip_line_endings
  installed_roundtrip_integrity
  installed_requirements_cli
  unit_part_record
  unit_part_library
  installed_part_evidence
  installed_part_review
  unit_mcp
  unit_mcp_server
  installed_mcp
  installed_mcp_session
  unit_stock
  installed_stock
  unit_reference
  installed_reference
  installed_reference_parts
  installed_reference_review
  unit_part_import
  installed_part_import
  unit_schematic
  unit_schematic_read
  unit_schematic_random
  unit_schematic_layout
  unit_schematic_overview
  unit_schematic_index
  unit_schematic_path
  installed_schematic
  installed_schematic_review
  unit_relayout
  installed_relayout
  unit_rail
  installed_rail_check
  installed_upgrade_check
  installed_schematic_check
  installed_eval
  installed_eval_merge
  installed_eval_parts
  installed_eval_apply
  unit_eval
  unit_snapshot_compare
  unit_sheet_rules
  unit_net_members
  unit_net_property
  unit_rule_inputs
  unit_expectation
  unit_preview
  unit_project_tx
  unit_tx_faults
  installed_tx
  unit_kicad_readers
  unit_pcb
  installed_constraints
  unit_sim_result
  unit_system_sim
  unit_system_omc
  unit_system_report
  installed_system_simulation
  unit_spice_data
  unit_spice_bench
  installed_simulate_circuit
  unit_vary_math
  unit_vary_study
  installed_simulate_variation
  unit_stress
  installed_stress_check
  unit_sheet_merge
  unit_upgrade
  installed_upgrade
  unit_decision
  unit_decision_faults
  unit_review
  installed_review
  unit_authority
  unit_authority_faults
  installed_native
  installed_session
  unit_drawings
  installed_drawings
  unit_handoff
  installed_handoff
)
set(CP_MANDATORY_CASES_POSIX
  ${CP_MANDATORY_CASES_COMMON}
  installed_real_kicad
  installed_roundtrip_real_kicad
  installed_roundtrip_connectivity_real_kicad
  installed_unicode_texts_real_kicad
  installed_real_part_evidence
  installed_schematic_real_kicad
  installed_schematic_real_local
  installed_schematic_real_numbers
  installed_schematic_real_detail
  installed_schematic_real_overview
  installed_relayout_real_kicad
  installed_schematic_real_check
  installed_constraints_real_kicad
  installed_simulate_real
  installed_variation_real
  installed_eval_real_kicad
  installed_findings_real_kicad
  installed_states_real_kicad
  installed_files_real_kicad
  installed_upgrade_real_kicad
  installed_native_real_kicad
  installed_schematic_real_drawings
  installed_posix_descriptors
  unit_posix_faults
)
set(CP_MANDATORY_CASES_WINDOWS
  ${CP_MANDATORY_CASES_COMMON}
  unit_win32_faults
)
# Synthetic-only builds (COPPERLINE_REAL_KICAD_TESTS=OFF) do not register the
# real KiCad cases and the real ngspice case. Portable, sanitizer, coverage and
# TSan jobs use this list.
list(REMOVE_ITEM CP_MANDATORY_CASES_POSIX installed_real_kicad
  installed_roundtrip_real_kicad installed_roundtrip_connectivity_real_kicad
  installed_unicode_texts_real_kicad
  installed_real_part_evidence
  installed_schematic_real_kicad installed_schematic_real_local
  installed_schematic_real_numbers installed_schematic_real_detail installed_schematic_real_overview installed_relayout_real_kicad installed_schematic_real_check
  installed_constraints_real_kicad
  installed_simulate_real
  installed_variation_real
  installed_eval_real_kicad installed_findings_real_kicad installed_states_real_kicad installed_files_real_kicad
  installed_upgrade_real_kicad
  installed_native_real_kicad
  installed_schematic_real_drawings)
set(CP_MANDATORY_CASES_POSIX_SYNTHETIC ${CP_MANDATORY_CASES_POSIX})
list(APPEND CP_MANDATORY_CASES_POSIX installed_real_kicad
  installed_roundtrip_real_kicad installed_roundtrip_connectivity_real_kicad
  installed_unicode_texts_real_kicad
  installed_real_part_evidence
  installed_schematic_real_kicad installed_schematic_real_local
  installed_schematic_real_numbers installed_schematic_real_detail installed_schematic_real_overview installed_relayout_real_kicad installed_schematic_real_check
  installed_constraints_real_kicad
  installed_simulate_real
  installed_variation_real
  installed_eval_real_kicad installed_findings_real_kicad installed_states_real_kicad installed_files_real_kicad
  installed_upgrade_real_kicad
  installed_native_real_kicad
  installed_schematic_real_drawings)

# The cases of engine/parts are mandatory too.
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/CopperlineParts.cmake")
list(APPEND CP_MANDATORY_CASES_POSIX ${CP_PART_CASES_POSIX})
list(APPEND CP_MANDATORY_CASES_POSIX_SYNTHETIC ${CP_PART_CASES_POSIX_SYNTHETIC})
list(APPEND CP_MANDATORY_CASES_WINDOWS ${CP_PART_CASES_WINDOWS})
