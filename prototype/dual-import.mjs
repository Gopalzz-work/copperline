// Fixed fixture adapter. The C11 experiment handles flat, named connectivity only.
import { deepStrictEqual, equal, ok } from 'node:assert/strict';
import { execFileSync } from 'node:child_process';

const refs = new Map([['LEFT/R1','R1'], ['LEFT/R2','R2'], ['RIGHT/R1','R3'], ['RIGHT/R2','R4'], ['U1','U1']]);
const labels = ['OUTA','INA_N','INA_P','VEE','INB_P','INB_N','OUTB','VCC'];
const keep = new Set(['source_component', 'source_net', 'source_port', 'source_trace']);

function only(array, context) {
  equal(array.length, 1, context);
  return array[0];
}

export function adapt(rows) {
  const ofType = type => rows.filter(r => r.type === type);
  const errors = rows.filter(r => r.error_type || r.type.endsWith('_error'));
  deepStrictEqual(errors, [], 'Refuse a builder error');
  const groups = ofType('source_group');
  const root = only(groups.filter(g => !g.parent_source_group_id), 'root');
  const children = groups.filter(g => g.parent_source_group_id === root.source_group_id && g.is_subcircuit);
  deepStrictEqual(children.map(g => g.name).sort(), ['LEFT','RIGHT']);
  equal(groups.length, 3);
  const byId = new Map();
  const parts = {};
  for (const row of ofType('source_component')) {
    const group = only(groups.filter(g => g.source_group_id === row.source_group_id), 'group');
    const path = group === root ? row.name : `${group.name}/${row.name}`;
    const ref = refs.get(path);
    ok(ref && !parts[ref] && !byId.has(row.source_component_id), `Ambiguous instance ${path}`);
    const amp = ref === 'U1';
    equal(row.ftype, amp ? 'simple_chip' : 'simple_resistor');
    equal(row.manufacturer_part_number, amp ? 'LM2904P' : 'RC0603FR-0710KL');
    if (!amp) equal(row.resistance, 10000);
    const pcb = only(ofType('pcb_component').filter(p => p.source_component_id === row.source_component_id), ref);
    const terminals = ofType('source_port').filter(p => p.source_component_id === row.source_component_id);
    const pins = terminals.map(p => p.pin_number).sort((a,b) => a-b);
    deepStrictEqual(pins, amp ? [1,2,3,4,5,6,7,8] : [1,2]);
    const pads = {};
    for (const terminal of terminals) {
      if (amp) equal(terminal.name, labels[terminal.pin_number - 1]);
      const port = only(ofType('pcb_port').filter(p => p.source_port_id === terminal.source_port_id), 'PCB port');
      equal(port.pcb_component_id, pcb.pcb_component_id);
      const pad = only(ofType(amp ? 'pcb_plated_hole' : 'pcb_smtpad').filter(p => p.pcb_port_id === port.pcb_port_id), 'pad');
      equal(pad.pcb_component_id, pcb.pcb_component_id);
      ok(pad.port_hints.includes(String(terminal.pin_number)), 'pin/pad mismatch');
      pads[terminal.pin_number] = {x:pad.x, y:pad.y, drill:pad.hole_diameter ?? null};
    }
    byId.set(row.source_component_id, ref);
    parts[ref] = {path, mpn:row.manufacturer_part_number, pins, pads,
      value:amp ? 'LM2904' : '10k', footprint:amp ? 'Package_DIP:DIP-8_W7.62mm' : 'Resistor_SMD:R_0603_1608Metric'};
  }
  equal(byId.size, refs.size);
  const flat = rows.filter(row => keep.has(row.type)).map(row => row.type === 'source_component'
    ? {...row, name:byId.get(row.source_component_id)} : row);
  return {flat, parts};
}

export function importGraph(binary, rows) {
  const {flat, parts} = adapt(rows);
  const output = execFileSync(binary, [], {input:JSON.stringify(flat), encoding:'utf8', timeout:5000});
  const entries = output.trim().split(/\r?\n/).map(line => line.split(' '));
  const graph = new Map(entries);
  equal(entries.length, 16);
  equal(graph.size, entries.length);
  return {parts, graph};
}
