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

/** Builder warnings about connections. The others stay in the report only. */
const CONNECTIVITY = ['source_pin_missing_trace_warning',
  'source_confusing_net_name_warning'];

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
    if (CONNECTIVITY.includes(row.type)) {
      warnings.push({ reason: 'builder_connectivity',
        message: `${path === undefined ? '' : `${path}: `}${row.message}` });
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
