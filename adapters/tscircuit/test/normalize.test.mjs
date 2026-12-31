// Rules of the normalizer on small documents written by hand. No packages run.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import test from 'node:test';
import { BUILDER_WARNINGS } from '../lib/decisions.mjs';
import { diagnostics, normalize } from '../lib/normalize.mjs';
import { adapterRoot } from './helpers.mjs';

const port = (n, component, group, net) => ({ type: 'source_port',
  source_port_id: `p${component}${n}`, name: `pin${n}`, pin_number: n,
  port_hints: [`pin${n}`, String(n)], source_component_id: `c${component}`,
  subcircuit_id: `s${group}`, subcircuit_connectivity_map_key: `k${net}` });
const wire = (n, component, net) => ({ type: 'source_trace',
  source_trace_id: `t${component}${n}`,
  connected_source_port_ids: [`p${component}${n}`],
  connected_source_net_ids: [`n${net}`], subcircuit_id: 's0',
  subcircuit_connectivity_map_key: `k${net}` });
const net = (id, name) => ({ type: 'source_net', source_net_id: `n${id}`, name,
  member_source_group_ids: [], subcircuit_id: 's0',
  subcircuit_connectivity_map_key: `k${id}` });
const part = (id, name, group) => ({ type: 'source_component',
  source_component_id: `c${id}`, ftype: 'simple_resistor', name,
  resistance: 100, source_group_id: `g${group}` });
const group = (id, name) => ({ type: 'source_group', source_group_id: `g${id}`,
  name, is_subcircuit: true, subcircuit_id: `s${id}`,
  parent_source_group_id: 'g0', parent_subcircuit_id: 's0' });

const raw = () => [
  { type: 'source_project_metadata', software_used_string: 'x' },
  { type: 'source_group', source_group_id: 'g0', is_subcircuit: true,
    was_automatically_named: true, subcircuit_id: 's0' },
  group(1, 'A'), group(2, 'B'),
  part(1, 'R1', 1), part(2, 'R1', 2),
  port(1, 1, 1, 1), port(2, 1, 1, 2), port(1, 2, 2, 1), port(2, 2, 2, 2),
  net(1, 'IN'), net(2, 'OUT'),
  wire(1, 1, 1), wire(2, 1, 2), wire(1, 2, 1), wire(2, 2, 2),
  { type: 'pcb_board', pcb_board_id: 'b' },
];
const find = (rows, key, value) => rows.find(row => row[key] === value);
const refused = (rows, reason, units) =>
  assert.throws(() => normalize(rows, units), error => {
    assert.equal(error.reason, reason, error.message);
    return true;
  });
const mapping = (...units) => ({ schema: 'copperline.unit-mapping.v1',
  components: [{ component: '/A/R1', units }] });

test('repeated local names get distinct identities from their paths', () => {
  const { records } = normalize(raw());
  assert.deepEqual(records.filter(row => row.type === 'source_component')
    .map(row => [row.source_component_id, row.name, row.source_group_id]),
  [['A.R1', 'R1', 'A'], ['B.R1', 'R1', 'B']]);
});

test('record order does not change the result', () => {
  assert.deepEqual(normalize(raw().reverse()).records, normalize(raw()).records);
});

test('the input is not changed and each rule is reported', () => {
  const rows = raw();
  const { report: { rules } } = normalize(rows);
  assert.deepEqual(rows, raw());
  assert.deepEqual(rules.map(rule => [rule.rule, rule.count]), [
    ['drop_field:source_net.subcircuit_connectivity_map_key', 2],
    ['drop_field:source_port.subcircuit_connectivity_map_key', 4],
    ['drop_field:source_trace.subcircuit_connectivity_map_key', 4],
    ['drop_record:pcb_board', 1], ['drop_record:source_project_metadata', 1],
    ['name_root_group', 1], ['path_identity', 15]]);
});

test('an unknown field is kept, so that the engine can refuse it', () => {
  const rows = raw();
  find(rows, 'source_component_id', 'c1').new_field = 1;
  find(rows, 'source_net_id', 'n1').scope = ['X'];
  const { records } = normalize(rows);
  assert.equal(records.find(row => row.source_component_id === 'A.R1')
    .new_field, 1);
  const net = records.find(row => row.type === 'source_net' &&
    row.name === 'IN');
  assert.deepEqual(net.scope, ['X']);
  assert.equal(net.source_net_id, 'IN');
});

test('dropped choices, notes and unconnected pins stay in the report', () => {
  const rows = raw();
  const left = find(rows, 'source_component_id', 'c1');
  left.symbol_display_value = 'red';
  rows.splice(rows.findIndex(row => row.source_trace_id === 't11'), 1);
  const open = find(rows, 'source_port_id', 'p11');
  delete open.subcircuit_connectivity_map_key;
  open.do_not_connect = true;
  rows.push({ type: 'pcb_component', source_component_id: 'c1',
    do_not_place: false, metadata: { kicad_footprint: {
      footprintName: 'R_0603', attributes: { exclude_from_bom: false } } } },
  { type: 'cad_component', source_component_id: 'c1',
    footprinter_string: 'res0603' },
  { type: 'schematic_component', source_component_id: 'c1',
    symbol_name: 'zener_diode_right',
    metadata: { kicad_symbol: { symbolName: 'D_Zener', inBom: true } } },
  { type: 'schematic_text', text: 'Fit after test' },
  { type: 'schematic_text', text: 'R1', schematic_component_id: 'x' });
  const { report } = normalize(rows);
  assert.deepEqual(report.dropped_choices, [{ component: '/A/R1',
    display_value: ['red'], footprint: ['res0603'],
    kicad_footprint: ['R_0603'], kicad_symbol: ['D_Zener'],
    symbol: ['zener_diode_right'] }]);
  assert.deepEqual(report.drawing_notes, ['Fit after test']);
  assert.deepEqual(report.no_connects, [{ component: '/A/R1', pin: 1 }]);
  assert.deepEqual(report.assumptions,
    [{ component: '/B/R1', assumption: 'fitted' }]);
});

test('the undocumented LED label is removed and reported', () => {
  const rows = raw();
  find(rows, 'source_component_id', 'c1').symbol_display_value = 'red';
  const { records, report: { rules } } = normalize(rows);
  assert.ok(!records.some(row => 'symbol_display_value' in row));
  assert.ok(rules.some(rule => rule.rule ===
    'drop_field:source_component.symbol_display_value' && rule.count === 1));
});

for (const [name, change, reason] of [
  ['an error record under an ignored prefix',
    rows => rows.push({ type: 'pcb_trace_error', message: 'x' }),
    'builder_error'],
  ['an error_type on a normal record',
    rows => { rows[4].error_type = 'x'; }, 'builder_error'],
  ['an unknown record type', rows => rows.push({ type: 'source_other' }),
    'unsupported_construct'],
  ['a pin without a number',
    rows => { delete find(rows, 'source_port_id', 'p11').pin_number; },
    'unmapped_pin'],
  ['a pin number that contradicts the hints',
    rows => { find(rows, 'source_port_id', 'p11').pin_number = 7; },
    'unmapped_pin'],
  ['a pin of an unknown part',
    rows => { find(rows, 'source_port_id', 'p11').source_component_id = 'c9'; },
    'missing_reference'],
  ['a trace to an unknown pin',
    rows => { find(rows, 'source_trace_id', 't11')
      .connected_source_port_ids = ['p99']; }, 'unmapped_pin'],
  ['a trace to an unknown net',
    rows => { find(rows, 'source_trace_id', 't11')
      .connected_source_net_ids = ['n9']; }, 'missing_reference'],
  ['a null value', rows => { rows[4].resistance = null; }, 'invalid_value'],
  ['a null in a field without its own rule',
    rows => { rows[4].voltage_rating_volts = null; }, 'invalid_value'],
  ['a missing value', rows => { delete rows[4].resistance; }, 'invalid_value'],
  ['two parts with one path', rows => { rows[5].source_group_id = 'g1'; },
    'duplicate_identity'],
  ['a name with the separator', rows => { rows[4].name = 'R.1'; },
    'invalid_name'],
  ['a group loop', rows => { rows[2].parent_source_group_id = 'g1'; },
    'unsupported_hierarchy'],
  ['two root groups', rows => { delete rows[2].parent_source_group_id; },
    'unsupported_hierarchy'],
  ['a group with an automatic name',
    rows => { rows[2].was_automatically_named = true; },
    'unsupported_hierarchy'],
  ['an identity over the engine limit',
    rows => { rows[4].name = 'R'.repeat(63); }, 'limit_exceeded'],
  ['a connection that only the builder net key states',
    rows => { rows.splice(rows.findIndex(
      row => row.source_trace_id === 't11'), 1); }, 'connectivity_mismatch'],
  ['two nets that the builder joins',
    rows => { for (const row of rows) {
      if (row.subcircuit_connectivity_map_key === 'k2') {
        row.subcircuit_connectivity_map_key = 'k1';
      }
    } }, 'connectivity_mismatch'],
  ['a trace key that contradicts its net',
    rows => { find(rows, 'source_trace_id', 't11')
      .subcircuit_connectivity_map_key = 'k2'; }, 'connectivity_mismatch'],
  ['a trace without the key of its net',
    rows => { delete find(rows, 'source_trace_id', 't11')
      .subcircuit_connectivity_map_key; }, 'connectivity_mismatch'],
  ['two parts without pins and with one path',
    rows => rows.push(part(3, 'H1', 1), part(4, 'H1', 1)),
    'duplicate_identity'],
  ['two groups with one path', rows => { rows[3].name = 'A';
    rows[5].name = 'R2'; }, 'duplicate_identity'],
  ['two empty groups with one path',
    rows => rows.push(group(3, 'C'), group(4, 'C')), 'duplicate_identity'],
  ['a group and a nested subcircuit with one path',
    rows => rows.push({ type: 'source_group', source_group_id: 'g3',
      name: 'A', parent_source_group_id: 'g0' }), 'duplicate_identity'],
  ['two nets with one name in one block',
    rows => { find(rows, 'source_net_id', 'n2').name = 'IN'; },
    'duplicate_identity'],
  ['two nets with one name in one nested block',
    rows => { for (const id of ['n1', 'n2']) {
      Object.assign(find(rows, 'source_net_id', id),
        { name: 'MID', subcircuit_id: 's1' });
    } }, 'duplicate_identity'],
  ['two pins with one number',
    rows => { Object.assign(find(rows, 'source_port_id', 'p12'),
      { name: 'pin1', pin_number: 1, port_hints: ['pin1', '1'] }); },
    'duplicate_identity'],
  ['a pin without a number in its hints',
    rows => { find(rows, 'source_port_id', 'p11').port_hints = ['anode']; },
    'unmapped_pin'],
  ['a pin whose hints name two numbers',
    rows => { find(rows, 'source_port_id', 'p11').port_hints.push('2'); },
    'unmapped_pin'],
  ['a pin whose name is another number',
    rows => { find(rows, 'source_port_id', 'p11').name = 'pin2'; },
    'unmapped_pin'],
  ['a connected pin that must stay open',
    rows => { find(rows, 'source_port_id', 'p11').do_not_connect = true; },
    'unsupported_connection'],
  ['an open pin that must be connected',
    rows => { rows.splice(rows.findIndex(
      row => row.source_trace_id === 't11'), 1);
    const open = find(rows, 'source_port_id', 'p11');
    delete open.subcircuit_connectivity_map_key;
    open.must_be_connected = true; }, 'unsupported_connection'],
  ...[['a part that is not fitted', 'pcb_component', { do_not_place: true }],
    ['a fitted state that is not a boolean', 'pcb_component',
      { do_not_place: 'yes' }],
    ['a drawn part that is not fitted', 'schematic_component',
      { do_not_place: true }],
    ['a footprint outside the parts list', 'pcb_component', { metadata: {
      kicad_footprint: { attributes: { exclude_from_bom: true } } } }],
    ['a footprint outside the position file', 'pcb_component', { metadata: {
      kicad_footprint: { attributes: { exclude_from_pos_files: true } } } }],
    ['a symbol outside the parts list', 'schematic_symbol',
      { metadata: { kicad_symbol: { inBom: false } } }],
    ['a symbol that is not on the board', 'schematic_component',
      { metadata: { kicad_symbol: { onBoard: false } } }],
  ].map(([name, type, more]) => [name, rows => rows.push(
    { type, source_component_id: 'c2', ...more }), 'unsupported_construct']),
]) {
  test(`refuse ${name}`, () => {
    const rows = raw();
    change(rows);
    refused(rows, reason);
  });
}

// Raw layout of part A/R1: its position and one pad for each pin.
const pad = (n, more) => ({ type: 'pcb_smtpad', pcb_component_id: 'b1',
  pcb_port_id: `q${n}`, port_hints: [`pin${n}`], ...more });
const layout = () => [{ type: 'pcb_component', pcb_component_id: 'b1',
  source_component_id: 'c1' }, ...[1, 2].map(n => ({ type: 'pcb_port',
  pcb_port_id: `q${n}`, source_port_id: `p1${n}` })), pad(1), pad(2)];
const free = { pcb_port_id: undefined };
const holed = more => pad(3, { ...free, type: 'pcb_plated_hole', ...more });

for (const [name, more, reason] of [
  ['a pad with a hint and without a pin', [pad(3, free)], 'unmapped_pad'],
  ['a pad with a null pin',
    [pad(3, { pcb_port_id: null, port_hints: ['EP'] })], 'unmapped_pad'],
  ['a hole with a hint and without a pin',
    [holed({ port_hints: ['unnamed_platedhole1', 'EP'] })], 'unmapped_pad'],
  ['a hole with only a name', [holed({ port_hints: ['TAB'] })],
    'unmapped_pad'],
  ['a pad on no part with a hint',
    [pad(3, { ...free, pcb_component_id: undefined })], 'unmapped_pad'],
  ['a hole on no part with a hint', [holed({ pcb_component_id: undefined,
    port_hints: ['unnamed_platedhole1', 'GND'] })], 'unmapped_pad'],
  ['a pad on no part with a pin', [pad(1, { pcb_component_id: undefined })],
    'unmapped_pad'],
  ['a pad with the number of another pin', [pad(1, { port_hints: ['2'] })],
    'unmapped_pad'],
  ['a pad with two numbers', [pad(1, { port_hints: ['1', 'pin2'] })],
    'unmapped_pad'],
  ['a pad with a pin of another part', [{ type: 'pcb_port',
    pcb_port_id: 'q9', source_port_id: 'p21' }, pad(1, { pcb_port_id: 'q9' })],
  'unmapped_pad'],
  ['a pad with an unknown PCB port', [pad(1, { pcb_port_id: 'q9' })],
    'missing_reference'],
  ['a pad with an unknown position', [pad(1, { pcb_component_id: 'b9' })],
    'missing_reference'],
  ['a PCB port of a pin that is gone', [{ type: 'pcb_port',
    pcb_port_id: 'q9', source_port_id: 'p99' }], 'missing_reference'],
  ['a position of a part that is gone', [{ type: 'pcb_component',
    pcb_component_id: 'b9', source_component_id: 'c9' }], 'missing_reference'],
  ['a label of a net that is gone', [{ type: 'schematic_net_label',
    source_net_id: 'n9' }], 'missing_reference'],
]) {
  test(`refuse ${name}`, () => refused([...raw(), ...layout(), ...more],
    reason));
}

for (const [name, change, warnings] of [
  ['one pad for each pin', rows => rows, []],
  ['two pads for one pin', rows => [...rows, pad(2)], []],
  ['a pad with a label and its number',
    rows => [...rows, pad(1, { port_hints: ['VCC', '1'] })], []],
  ['a mounting hole with a name on the board', rows => [...rows,
    holed({ port_hints: ['MH1'], pcb_component_id: undefined })], []],
  ['a pad without hints on the board', rows => [...rows,
    pad(3, { ...free, port_hints: undefined, pcb_component_id: undefined })],
  []],
  ['pads without hints on a part', rows => [...rows,
    pad(3, { ...free, port_hints: undefined }),
    pad(3, { ...free, port_hints: ['', ' '] }),
    holed({ port_hints: ['unnamed_platedhole12'] })],
  [['pad_without_pin', '/A/R1 has 3 pad(s)']]],
  ['a pin without a pad', rows => rows.slice(0, -1),
    [['pin_without_pad', '/A/R1 has no pad for pin(s) 2 (pin2)']]],
  ['copper with a trace or a net', rows => [...rows,
    { type: 'pcb_trace', source_trace_id: 't11' },
    { type: 'pcb_copper_pour', source_net_id: 'n1' }], []],
  ['copper without a trace or a net', rows => [...rows,
    { type: 'pcb_trace' }, { type: 'pcb_via' }, { type: 'pcb_via' },
    { type: 'pcb_copper_pour' }], [['copper_without_net', '1 pcb_trace'],
    ['copper_without_net', '2 pcb_via'],
    ['copper_without_net', '1 pcb_copper_pour']]],
]) {
  test(`accept ${name}`, () => {
    const found = normalize([...raw(), ...change(layout())]).warnings;
    assert.deepEqual(found.map(({ reason }) => reason),
      warnings.map(([reason]) => reason));
    warnings.forEach(([, text], i) =>
      assert.ok(found[i].message.includes(text), found[i].message));
  });
}

// Vary what is certain about the exposed pad of a part with pins 1 and 2.
for (const [name, hints, pin, more, certain] of [
  ['the next pin', ['thermalpad'], 3, [], true],
  ['the next pin and both names', ['EP', 'thermalpad'], 3, [], true],
  ['a gap in the numbers', ['thermalpad'], 4, [], false],
  ['a hint of the design', ['EP'], 3, [], false],
  ['another hint too', ['thermalpad', 'VCC'], 3, [], false],
  ['two such pads', ['thermalpad'], 3, [pad(3, { ...free,
    port_hints: ['thermalpad'] })], false],
  ['a number after a gap', ['thermalpad'], 4, [{ ...port(5, 1, 1, 0),
    subcircuit_connectivity_map_key: undefined }, {
    type: 'pcb_port', pcb_port_id: 'q5', source_port_id: 'p15' }, pad(5)],
  false],
]) {
  test(`the exposed pad with ${name} is ${certain ? '' : 'not '}certain`, () => {
    const rows = [...raw(), ...layout(), { ...port(pin, 1, 1, 0),
      subcircuit_connectivity_map_key: undefined },
    pad(3, { ...free, port_hints: hints }), ...more];
    if (!certain) return refused(rows, 'unmapped_pad');
    const { report, warnings } = normalize(rows);
    assert.deepEqual(warnings, []);
    return assert.deepEqual(report.assumptions
      .filter(({ assumption }) => assumption === 'exposed_pad'),
    [{ component: '/A/R1', assumption: 'exposed_pad', pin }]);
  });
}

test('refuse a document that is not a list of records', () => {
  refused({}, 'invalid_document');
  refused([1], 'invalid_document');
  refused([{ type: 1 }], 'invalid_document');
  refused([], 'unsupported_hierarchy');
});

test('a unit mapping keeps one part with explicit units', () => {
  const { records } = normalize(raw(),
    mapping({ unit: 1, pins: [1] }, { unit: 2, pins: [2] }));
  assert.equal(records.filter(row => row.type === 'source_component').length, 2);
  assert.equal(records.find(row => row.source_component_id === 'A.R1')
    .unit_count, 2);
  assert.deepEqual(records.filter(
    row => row.type === 'copperline_unit_mapping'), [{
    type: 'copperline_unit_mapping', source_component_id: 'A.R1',
    units: [{ unit: 1, pins: [1] }, { unit: 2, pins: [2] }] }]);
});

for (const [name, units, reason] of [
  ['an unmapped pin', mapping({ unit: 1, pins: [1] }), 'unmapped_pin'],
  ['a pin in two units', mapping({ unit: 1, pins: [1, 2] },
    { unit: 2, pins: [2] }), 'invalid_unit_mapping'],
  ['a pin that the part does not have', mapping({ unit: 1, pins: [1, 2, 3] }),
    'invalid_unit_mapping'],
  ['a gap in the unit numbers', mapping({ unit: 1, pins: [1] },
    { unit: 3, pins: [2] }), 'invalid_unit_mapping'],
  ['an unknown part', { schema: 'copperline.unit-mapping.v1',
    components: [{ component: '/R1', units: [{ unit: 1, pins: [1, 2] }] }] },
  'invalid_unit_mapping'],
  ['a second mapping for one part', { schema: 'copperline.unit-mapping.v1',
    components: [...mapping({ unit: 1, pins: [1, 2] }).components,
      ...mapping({ unit: 1, pins: [1, 2] }).components] },
  'invalid_unit_mapping'],
  ['another schema', { schema: 'x', components: [] }, 'invalid_unit_mapping'],
]) {
  test(`refuse a unit mapping with ${name}`, () => {
    refused(raw(), reason, units);
  });
}

// The packages are only read as text. A new version with another warning type
// fails here, so that a person decides about the type.
test('each warning type of the pinned packages has a decision', () => {
  const found = new Set();
  for (const name of ['circuit-json', '@tscircuit/core', '@tscircuit/checks']) {
    const directory = join(adapterRoot, 'node_modules', name, 'dist');
    for (const file of readdirSync(directory, { recursive: true })) {
      if (!/\.m?js$/.test(file)) continue;
      const text = readFileSync(join(directory, file), 'utf8');
      for (const [, type] of text.matchAll(/["'`]([a-z0-9_]+_warning)["'`]/g)) {
        found.add(type);
      }
    }
  }
  assert.ok(found.size > 0);
  assert.deepEqual([...found].sort(), Object.keys(BUILDER_WARNINGS).sort());
});

for (const [type, reason] of [...Object.entries(BUILDER_WARNINGS),
  ['source_brand_new_warning', 'builder_unknown_warning'],
  ['new_kind_warning', 'builder_unknown_warning']]) {
  test(`${type} ${reason ? 'is raised' : 'stays in the report'}`, () => {
    const row = { type, source_component_id: 'c1', message: 'Look',
      error_type: type };
    const rows = [...raw(), row];
    assert.deepEqual(diagnostics(rows), { errors: [], warnings: [row] });
    assert.deepEqual(normalize(rows).warnings,
      reason ? [{ reason, message: '/A/R1: Look' }] : []);
  });
}
