// tscircuit states some design intent only in its layout records, which the
// result does not keep. Refuse a state that changes the product. Report each
// other choice by the path of the part.
import { BUILDER_WARNINGS } from './decisions.mjs';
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

// Copper that states no net. It can join pins that the result leaves open.
const COPPER = { pcb_trace: 'source_trace_id', pcb_via: 'pcb_trace_id',
  pcb_copper_pour: 'source_net_id' };

function loneCopper(records) {
  return Object.entries(COPPER).flatMap(([type, field]) => {
    const { length } = records.filter(row => row.type === type &&
      (row[field] ?? '') === '');
    return length === 0 ? [] : [{ reason: 'copper_without_net', message:
      `The layout has ${length} ${type} record(s) without a trace or a net. ` +
      'The result does not have this copper. If it joins pins, connect them ' +
      'to a net.' }];
  });
}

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
  const warnings = loneCopper(records);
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
