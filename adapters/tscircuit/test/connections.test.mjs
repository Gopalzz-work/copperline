// Properties that tscircuit accepts without an effect on the connectivity.
import assert from 'node:assert/strict';
import test from 'node:test';
import { assertRefused, block, board, build, describe, resistor, wholeBoard }
  from './helpers.mjs';

const plain = resistor('R1');

// tscircuit accepts these properties and makes no trace for them.
const part = (type, name, more) =>
  `<${type} name="${name}" footprint="0603" ${more} />`;
const capacitor = more => part('capacitor', 'C1', `capacitance="1uF" ${more}`);
const joined = "connections={{pin1:'net.A'}}";
const land = (type, more) => '<chip name="U1" footprint={<footprint>' +
  `<${type} portHints={["pin1"]} connectsTo="net.A" ${more} />` +
  '</footprint>} />';
for (const [name, body, found] of [
  ['bypassFor and bypassTo', capacitor('bypassFor="net.A" bypassTo="net.B"'),
    'C1 has bypassFor "net.A"'],
  ...['bypassFor', 'bypassTo', 'decouplingFor', 'decouplingTo'].map(item =>
    [`only ${item}`, capacitor(`${item}="net.A"`), `C1 has ${item} "net.A"`]),
  ...['pullupFor', 'pullupTo', 'pulldownFor', 'pulldownTo'].map(item =>
    [`only ${item}`, resistor('R1', `${item}="net.A"`),
      `R1 has ${item} "net.A"`]),
  ['pullupFor with pulldownTo',
    resistor('R1', 'pullupFor="net.A" pulldownTo="net.B"'),
    'R1 has pullupFor "net.A"'],
  ['pullupFor beside another connection to that net',
    resistor('R1', "pullupFor=\"net.A\" connections={{pin2:'net.A'}}"),
    'R1 has '],
  ['a pull-up on a capacitor',
    capacitor('pullupFor="net.A" pullupTo="net.B"'), 'C1 has pullupFor'],
  ...[['resonator', 'frequency="8MHz" loadCapacitance="10pF"'],
    ['powersource', 'voltage="5V"'], ['antenna', '']].map(([type, more]) =>
    [`connections on a ${type}`, part(type, 'X1', `${more} ${joined}`),
      'X1 has connections "net.A"']),
  ['externallyConnectedPins on a jumper', '<jumper name="J1" ' +
    'footprint="pinrow2" externallyConnectedPins={[["pin1", "pin2"]]} />',
  'J1 has externallyConnectedPins "pin1"'],
  ['internallyConnectedPins on a pin header', '<pinheader name="J1" ' +
    'pinCount={2} footprint="pinrow2" internallyConnectedPins=' +
    '{[["pin1", "pin2"]]} />', 'J1 has internallyConnectedPins'],
  ['connectsTo on a trace', `${plain}<trace from=".R1 .pin1" to="net.A" ` +
    'connectsTo="net.B" />', 'trace has connectsTo "net.B"'],
  ['start and end on a trace', `${plain}<trace start=".R1 .pin1" ` +
    'end="net.A" />', 'trace has start ".R1 .pin1"'],
  ['start beside from and to', `${plain}<trace from=".R1 .pin1" to="net.A" ` +
    'start=".R1 .pin2" />', 'trace has start ".R1 .pin2"'],
  ['connectsTo on a plated hole', `${plain}<platedhole shape="circle" ` +
    'connectsTo=".R1 .pin1" pcbX={10} holeDiameter="1mm" ' +
    'outerDiameter="2mm" />', 'platedhole has connectsTo ".R1 .pin1"'],
  ['connectsTo on a plated hole of a footprint', land('platedhole',
    'shape="circle" holeDiameter="1mm" outerDiameter="2mm"'),
  'platedhole has connectsTo "net.A"'],
  ['connectsTo on a pad of a footprint',
    land('smtpad', 'shape="rect" width="1mm" height="1mm"'),
    'smtpad has connectsTo "net.A"'],
  ['connectsTo on a port of a chip', '<chip name="U1" footprint="soic8">' +
    '<port name="pin1" pinNumber={1} connectsTo="net.A" /></chip>',
  'pin1 has connectsTo "net.A"'],
  ['connectsTo on a port of a symbol', '<chip name="U1" footprint="soic8" ' +
    'symbol={<symbol><port name="pin1" pinNumber={1} connectsTo="net.A" ' +
    'schX={-1} /></symbol>} />', 'pin1 has connectsTo "net.A"'],
  ['a pin name as a property', resistor('R1', 'pin1="net.A"'),
    'R1 has pin1 "net.A"'],
]) {
  test(`refuse ${name}, because no trace exists`, t => {
    const result = build(t, board(body));
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message.startsWith(`design.tsx: ${found}`),
      result.report.error.message);
  });
}

test('refuse connections on the board, because no trace exists', t => {
  const result = build(t, wholeBoard("connections={{ X: 'net.A' }}"));
  assertRefused(result, 2, 'invalid_design');
  assert.match(result.report.error.message, /board has connections "net\.A"/);
});

test('connection properties that make a trace stay supported', t => {
  const result = build(t, board(
    capacitor('decouplingFor="net.A" decouplingTo="net.B"') +
    resistor('R1', 'pullupFor="net.A" pullupTo="net.B"') +
    resistor('R2', 'pulldownFor="net.A" pulldownTo="net.B"') +
    resistor('R3', "connections={{pin1:'net.A',pin2:['net.A']}}") +
    resistor('R4') + '<net name="A" connectsTo=".R4 .pin1" />' +
    '<netlabel net="B" connectsTo=".R4 .pin2" anchorSide="left" />' +
    resistor('R5') + '<trace path={[".R5 .pin1", "net.A"]} />' +
    '<copperpour connectsTo="net.A" layer="top" />'));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const parts = describe(result.file('design.circuit.json'));
  assert.deepEqual(Object.entries(parts).map(([path, { pins }]) =>
    [path, pins[1].net, pins[2].net]).sort(), [['/C1', 'A', 'B'],
    ['/R1', 'A', 'B'], ['/R2', 'A', 'B'], ['/R3', 'A', 'A'],
    ['/R4', 'A', 'B'], ['/R5', 'A', null]]);
});

test('builder warnings about connections reach the user', t => {
  const result = build(t, board(block('A', '', resistor('R1',
    "connections={{pin1:'net.V5'}}")) + resistor('R2',
    "connections={{pin1:'net.V5',pin2:'net.B'}}") +
    '<chip name="U1" footprint="soic8" />'));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.warnings.map(item => item.reason),
    ['builder_connectivity', 'builder_connectivity']);
  const [open, names] = result.report.warnings.map(item => item.message).sort();
  assert.equal(open, '/A/R1: Port pin2 on R1 is missing a trace');
  assert.match(names, /^Nets named "V5" are not all connected/);
  assert.ok(result.stderr.includes(`warning: ${open}\n`));
  assert.ok(result.stderr.includes(`warning: ${names}\n`));
});
