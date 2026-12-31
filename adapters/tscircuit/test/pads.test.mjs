// Each pad of a part has its pin in the result, or the user is told.
import assert from 'node:assert/strict';
import { join } from 'node:path';
import test from 'node:test';
import { assertRefused, board, build, copperline, describe, resistor,
  runAdapter, workspace } from './helpers.mjs';

const hinted = hints => hints === null ? ''
  : `portHints={${JSON.stringify(hints)}}`;
const pad = (hints, x) => `<smtpad ${hinted(hints)} shape="rect" ` +
  `width="1mm" height="1mm" pcbX={${x}} />`;
const hole = (hints, x, more = '') => `<platedhole ${hinted(hints)} ${more} ` +
  `shape="circle" holeDiameter="1mm" outerDiameter="2mm" pcbX={${x}} />`;
const two = pad(['pin1'], -2) + pad(['pin2'], 0);
const chip = (footprint, more = '') => '<chip name="U1" footprint=' +
  (footprint.startsWith('<') ? `{<footprint>${footprint}</footprint>}`
    : `"${footprint}"`) + ` ${more} />`;
const labels = (count, more = '') => 'pinLabels={{ ' + Array.from(
  { length: count }, (_, i) => `pin${i + 1}: 'P${i + 1}'`).join(', ') +
  `${more} }}`;
const listed = pins => 'schPinArrangement={{ leftSide: { direction: ' +
  `'top-to-bottom', pins: [${pins}] } }}`;
const qfn = 'qfn16_thermalpad';

/** Normalize the raw output of a build again, as an existing export. */
function exported(t, result) {
  return runAdapter(['normalize', '--circuit-json',
    result.file('builder-output.json'), '--out', join(workspace(t), 'out'),
    '--copperline', copperline()]);
}

for (const [name, part, hint, fix] of [
  ['the pins that schPinArrangement does not list',
    chip('soic8', listed([1, 2, 3, 4])),
    '/U1 has 4 pad(s) without a pin, with the hints ["5"], ["6"]', 'pin5'],
  ['the pins that the sizes of the sides do not count',
    chip('soic8', 'schPinArrangement={{ leftSize: 2, rightSize: 2 }}'),
    '["5"], ["6"], ["7"], ["8"]', 'pin5'],
  ['the exposed pad of a chip with 16 labels', chip(qfn, labels(16)),
    '["thermalpad"]', "pinN: ['NAME', 'thermalpad']"],
  ['an exposed pad that is not the next pin',
    chip(qfn, labels(16, ", pin20: 'EP'")), 'Pins without a pad: 20 (EP)',
    "pin20: ['NAME', 'thermalpad']"],
  ['an exposed pad with two pins for it',
    chip(qfn, labels(16, ", pin17: 'EP', pin18: 'GND'")),
    'Pins without a pad: 17 (EP), 18 (GND)', 'thermalpad'],
  ['an exposed pad of a JSX footprint', chip(two + pad(['EP'], 2), labels(2)),
    '["EP"]', "pinN: ['NAME', 'EP']"],
  ['a label that is not the hint of the pad',
    chip(two + pad(['EP'], 2), labels(2, ", pin3: 'GND'")),
    'Pins without a pad: 3 (GND)', "pin3: ['NAME', 'EP']"],
  ['a plated hole with a hint', chip(two + hole(['EP'], 3), labels(2)),
    '["EP"]', "pinN: ['NAME', 'EP']"],
  ['a plated hole with only a name',
    chip(two + hole(null, 3, 'name="TAB"'), labels(2)), '["TAB"]',
    'remove its hints and its name'],
  ['more holes than the pin count of a header', '<pinheader name="J1" ' +
    'pinCount={2} footprint="pinrow4" />', '/J1 has 2 pad(s) without a pin',
  'pin3'],
]) {
  test(`refuse a design that loses ${name}`, t => {
    const result = build(t, board(part));
    assertRefused(result, 2, 'unmapped_pad');
    const { message } = result.report.error;
    assert.ok(message.includes(hint), message);
    assert.ok(message.includes(fix), message);
    assertRefused(exported(t, result), 2, 'unmapped_pad');
  });
}

const numbers = count => Array.from({ length: count }, (_, i) => i + 1);
for (const [name, part, pins, warnings = [], assumptions = []] of [
  ['all pins listed', chip('soic8', listed(numbers(8))), numbers(8)],
  ['all pins labelled and some listed',
    chip('soic8', `${labels(8)} ${listed([1, 2])}`), numbers(8)],
  ['some pins labelled', chip('soic8', labels(2)), numbers(8)],
  ['no labels and an exposed pad', chip(qfn), numbers(17)],
  // tscircuit does not join this label and the pad, but nothing else fits.
  ['the exposed pad labelled as the next pin',
    chip(qfn, labels(16, ", pin17: 'EP'")), numbers(17), [],
    [{ component: '/U1', assumption: 'exposed_pad', pin: 17 }]],
  ['the exposed pad labelled with its hint',
    chip(qfn, labels(16, ", pin17: ['EP', 'thermalpad']")), numbers(17)],
  ['the hint EP as the label', chip(two + pad(['EP'], 2),
    labels(2, ", pin3: 'EP'")), [1, 2, 3]],
  ['overlapping pads on one pin', chip(two + pad(['pin2'], 0.5)), [1, 2]],
  ['a mounting hole, a named one and a fiducial on the board',
    chip(two) + hole(null, 8) + hole(null, 12, 'name="MH1"') +
    '<hole diameter="3mm" pcbX={16} /><fiducial name="F1" pcbX={-8} ' +
    'padDiameter="1mm" soldermaskPullback="1mm" />', [1, 2]],
  ['a hole without copper in a footprint',
    chip(`${two}<hole diameter="1mm" pcbX={4} />`), [1, 2]],
  ['a pad and a plated hole without hints',
    chip(two + pad(null, 3) + hole(null, 6)), [1, 2],
    [['pad_without_pin', '/U1 has 2 pad(s) without a pin']]],
  ['a label for a pin that the footprint does not have',
    chip('soic8', labels(9)), numbers(9),
    [['pin_without_pad', '/U1 has no pad for pin(s) 9 (P9)']]],
  ['an empty footprint', '<resistor name="U1" resistance="1k" ' +
    'footprint={<footprint>{null}</footprint>} />', [1, 2],
  [['pin_without_pad', '1 (pin1), 2 (pin2)']]],
]) {
  test(`accept a part with ${name}`, t => {
    const result = build(t, board(part));
    assert.equal(result.status, 0, JSON.stringify(result.report));
    const U1 = describe(result.file('design.circuit.json'))['/U1'];
    assert.deepEqual(Object.keys(U1.pins).map(Number), pins);
    for (const { report } of [result, exported(t, result)]) {
      const found = report.warnings.filter(({ reason }) =>
        reason !== 'builder_connectivity');
      assert.deepEqual(found.map(({ reason }) => reason),
        warnings.map(([reason]) => reason));
      warnings.forEach(([, text], i) =>
        assert.ok(found[i].message.includes(text), found[i].message));
      assert.deepEqual(report.assumptions.filter(({ assumption }) =>
        assumption !== 'one_unit'), assumptions);
    }
  });
}

test('separate pads on one pin are refused and not lost', t => {
  const result = build(t, board(chip(two + pad(['pin2'], 6))));
  assert.equal(result.status, 2, JSON.stringify(result.report));
  assert.match(result.report.error.message, /internal_connection/);
});

test('the net of an exposed pad stays with its label', t => {
  const result = build(t, board(chip(qfn, labels(16, ", pin17: 'EP'") +
    " connections={{ EP: 'net.GND' }}")));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.equal(describe(result.file('design.circuit.json'))['/U1']
    .pins[17].net, 'GND');
});

// tscircuit ignores each of these without a message.
for (const [name, part, found] of [
  ['noConnect', chip('soic8', 'noConnect={["pin9"]}'), 'noConnect for pin9'],
  ['noConnect by label', chip('soic8', 'noConnect={["NC"]}'),
    'noConnect for NC'],
  ['pinAttributes', chip('soic8',
    'pinAttributes={{ pin9: { mustBeConnected: true } }}'),
  'pinAttributes for pin9'],
  ['a label in a list', '<pinheader name="U1" pinCount={2} ' +
    "footprint=\"pinrow2\" pinLabels={['A', 'B', 'C']} />",
  'pinLabels for pin3'],
  ['a label in an object', '<pinheader name="U1" pinCount={2} ' +
    "footprint=\"pinrow2\" pinLabels={{ pin1: 'A', pin3: 'C' }} />",
  'pinLabels for pin3'],
]) {
  test(`refuse ${name} for a pin that does not exist`, t => {
    const result = build(t, board(part));
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message
      .startsWith(`design.tsx: U1 has ${found}, but it has no such pin.`),
    result.report.error.message);
  });
}

test('refuse noConnect on a kind of part that ignores it', t => {
  const result = build(t, board(resistor('R1', 'noConnect={["pin1"]}')));
  assertRefused(result, 2, 'invalid_design');
  assert.match(result.report.error.message,
    /R1 has noConnect, which has no effect .* doNotConnect/);
});

test('a property of a part that tscircuit ignores gives a warning', t => {
  const result = build(t, board(resistor('R1', 'maxVoltage="50V" ' +
    'saturation={false} pinLabels={{ pin1: "IN" }}') +
    '<capacitor name="C1" capacitance="1uF" maxVoltageRating="10V" ' +
    'equivalentSeriesResistance="1" footprint="0603" />' +
    '<battery name="B1" voltage="3V" footprint="0603" />' +
    chip('soic8', 'manufacturerPartNumber="X" supplierPartNumbers={{ ' +
      'jlcpcb: ["C1"] }} datasheetUrl="https://example.com" pinAttributes={{ ' +
      'pin1: { requiresVoltge: "5V", requiresPower: true, ' +
      'requiredVoltageTolerance: 0.1 } } as any}')));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.warnings.filter(({ reason }) =>
    reason === 'property_without_record').map(({ message }) =>
    message.replace(/\. tscircuit.*/, '')).sort(), [
    '/B1 has voltage', '/C1 has equivalentSeriesResistance',
    '/R1 has maxVoltage', '/R1 has pinLabels',
    '/U1 has pinAttributes.pin1.requiredVoltageTolerance',
    '/U1 has pinAttributes.pin1.requiresVoltge']);
});

test('rules for pins by number, label and alias stay supported', t => {
  const result = build(t, board(chip('soic8', labels(2, ", pin3: ['A', 'B']") +
    ' noConnect={["pin4", "P2"]} pinAttributes={{ B: { doNotConnect: true ' +
    '}, 5: { requiresPower: true } }}')));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.no_connects.map(({ pin }) => pin).sort(),
    [2, 3, 4]);
});

for (const [name, property, value] of [
  ['a footprint component', 'footprint', '<Land />'],
  ['an empty fragment as a footprint', 'footprint', '<></>'],
  ['a symbol component', 'footprint="0603" symbol', '<Land />'],
  ['a CAD model component', 'footprint="0603" cadModel', '<Land />'],
]) {
  test(`refuse ${name} that gives nothing`, t => {
    const result = build(t, `const Land = (): any => null;\n${board(
      `<resistor name="R1" resistance="1k" ${property}={${value}} />`)}`);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, new RegExp('^design\\.tsx: R1 ' +
      `has an element in ${property.split(' ').at(-1)} that gives nothing`));
  });
}

for (const [name, body] of [
  ['a hole with a hint', hole(['GND'], 9)], ['a pad with a hint',
    pad(['GND'], 9)], ['a pad that takes a pin of a part', pad(['pin1'], -1)],
]) {
  test(`refuse ${name} on no part`, t => {
    const result = build(t, board(resistor('R1') + body));
    assertRefused(result, 2, 'unmapped_pad');
    assert.match(result.report.error.message, /is on no part/);
  });
}

for (const [kind, text] of [['DrcCheck', '<drccheck name="D1" checkFn={() => []} />'],
  ['Bus', '<bus name="B1" connections={[".R1 > .pin1"]} />']]) {
  test(`refuse a ${kind}, which the table refuses`, t => {
    const result = build(t, board(
      `${resistor('R1', "connections={{ pin1: 'net.A', pin2: 'net.B' }}")}` +
      text));
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, new RegExp(`is a ${kind}, `));
  });
}

test('an ignored property of a net or a trace gives a warning', t => {
  const result = build(t, board(`${resistor('R1')}<net name="A" isPowerNet ` +
    'isForPower /><trace from=".R1 .pin1" to="net.A" maxLength="9mm" ' +
    'maxCurrent="1A" />'));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.warnings.filter(({ reason }) =>
    reason === 'property_without_record').map(({ message }) =>
    message.replace(/\. tscircuit.*/, '')), ['/A has isForPower',
    '/trace has maxCurrent']);
});

test('copper without a net gives a warning', t => {
  const point = x => `{ route_type: 'wire', x: ${x}, y: 0, width: 0.2, ` +
    "layer: 'top' }";
  const result = build(t, board(resistor('R1') + '<group name="G" pcbX={9}>' +
    `<pcbtrace route={[${point(0)}, ${point(3)}]} /></group>`));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const [found] = result.report.warnings.filter(({ reason }) =>
    reason === 'copper_without_net');
  assert.match(found.message, /1 pcb_trace record/);
});

test('a breakout point on a connected pin is only a layout hint', t => {
  const part = net => '<breakout name="K">' + resistor('R1', net) +
    '<breakoutpoint connection=".R1 .pin1" pcbX={3} /></breakout>';
  const result = build(t, board(part("connections={{ pin1: 'net.A' }}")));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.equal(describe(result.file('design.circuit.json'))['/K/R1']
    .pins[1].net, 'A');
  const open = build(t, board(part('')));
  assertRefused(open, 2, 'invalid_design');
  assert.match(open.report.error.message,
    /breakoutpoint has connection "\.R1 \.pin1" to a pin without a net/);
});
