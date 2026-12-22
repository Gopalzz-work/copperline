// tscircuit states some design intent only in its layout records, which the
// result does not keep. Refuse a state that changes the product. Report each
// other choice by the path of the part.
import { refuse } from './errors.mjs';

const recovery = 'The engine cannot express it. Remove it from the design and ' +
  'keep the decision in a reviewed document.';

/** A boolean with a neutral value. Anything else changes the product. */
const FITTED = [
  [row => row.do_not_place, false, 'do_not_place'],
  [row => row.metadata?.kicad_footprint?.attributes?.exclude_from_bom, false,
    'exclude_from_bom'],
  [row => row.metadata?.kicad_footprint?.attributes?.exclude_from_pos_files,
    false, 'exclude_from_pos_files'],
  [row => row.metadata?.kicad_symbol?.inBom, true, 'inBom'],
  [row => row.metadata?.kicad_symbol?.onBoard, true, 'onBoard'],
];

// Sorted, because the keys appear in the report in this order.
const CHOICES = [
  ['display_value', row => row.type === 'source_component'
    ? row.symbol_display_value : undefined],
  ['footprint', row => row.footprinter_string],
  ['kicad_footprint', row => row.metadata?.kicad_footprint?.footprintName],
  ['kicad_symbol', row => row.metadata?.kicad_symbol?.symbolName],
  ['symbol', row => row.type === 'schematic_component'
    ? row.symbol_name : undefined],
];

/**
 * Each warning type of the pinned packages: the reason for a warning of the
 * adapter, or null if it stays only in builder.warnings of the report. A type
 * that is not here becomes a warning too.
 */
export const BUILDER_WARNINGS = {
  source_confusing_net_name_warning: 'builder_connectivity',
  source_pin_missing_trace_warning: 'builder_connectivity',
  // The design states something, and the result does not have it.
  source_property_ignored_warning: 'builder_ignored_property',
  // The part and the footprint of the design do not agree or do not exist.
  source_part_not_found_warning: 'builder_part',
  supplier_footprint_mismatch_warning: 'builder_part',
  // Advice about names, missing attributes, part numbers and stock.
  source_component_availability_warning: null,
  source_component_pins_underspecified_warning: null,
  source_missing_manufacturer_part_number_warning: null,
  source_no_ground_pin_defined_warning: null,
  source_no_power_pin_defined_warning: null,
  source_refdes_convention_warning: null,
  source_unnamed_trace_warning: null,
  // Layout, routing, drawing and 3D data, which the result does not have.
  cad_explosion_collision_check_warning: null,
  pcb_bus_routing_constraint_warning: null,
  pcb_component_missing_courtyard_warning: null,
  pcb_connector_not_in_accessible_orientation_warning: null,
  pcb_copper_pour_isolated_warning: null,
  pcb_fabricator_extra_charge_warning: null,
  pcb_keepout_overlap_warning: null,
  pcb_manual_edit_conflict_warning: null,
  pcb_trace_style_warning: null,
  pcb_trace_too_long_warning: null,
  pcb_trace_too_many_vias_warning: null,
  pcb_trace_warning: null,
  schematic_component_overlap_warning: null,
  schematic_component_styling_warning: null,
  schematic_element_outside_sheet_warning: null,
  schematic_manual_edit_conflict_warning: null,
  schematic_missing_sheet_warning: null,
  schematic_sheet_styling_warning: null,
};

function warningReason(type) {
  if (!type.endsWith('_warning')) return null;
  const reason = BUILDER_WARNINGS[type];
  return reason === undefined ? 'builder_unknown_warning' : reason;
}

/** pathOf gives the part path for a raw component ID, or undefined. */
export function droppedMeaning(records, pathOf) {
  const choices = new Map();
  const placed = new Set();
  const notes = [];
  const warnings = [];
  for (const row of records) {
    const path = pathOf(row.source_component_id);
    for (const [read, neutral, name] of FITTED) {
      const value = read(row);
      if (value !== undefined && value !== neutral) {
        refuse('unsupported_construct', `${path ?? row.type} has ${name}: ` +
          `${JSON.stringify(value)}, so it is not a normal fitted part.`,
        recovery);
      }
    }
    const reason = warningReason(row.type);
    if (reason !== null) {
      warnings.push({ reason, message: (path === undefined ? '' : `${path}: `) +
        `${row.message ?? row.type}` });
    }
    if (row.type === 'pcb_component') placed.add(path);
    if (row.type === 'schematic_text' && !row.schematic_component_id &&
        !row.schematic_symbol_id && !row.source_trace_id) {
      notes.push(row.text);
    }
    for (const [name, read] of CHOICES) {
      const value = read(row);
      if (path === undefined || value === undefined) continue;
      const entry = choices.get(path) ?? {};
      choices.set(path, entry);
      entry[name] = [...new Set([...(entry[name] ?? []), value])].sort();
    }
  }
  return { placed, warnings, drawing_notes: notes.sort(),
    dropped_choices: [...choices].sort(([a], [b]) => (a < b ? -1 : 1))
      .map(([component, entry]) => ({ component, ...Object.fromEntries(
        CHOICES.filter(([name]) => name in entry)
          .map(([name]) => [name, entry[name]])) })) };
}
