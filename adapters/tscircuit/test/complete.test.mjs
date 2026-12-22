// Everything that a design makes reaches the output, or the build is refused.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { assertRefused, block, board, build, component, describe, readJson,
  resistor } from './helpers.mjs';

const design = (body, head = '') =>
  `${head}\nexport default () => (${body});\n`;
const inBoard = body =>
  `<board width="60mm" height="40mm" routingDisabled>${body}</board>`;
const [R1, R2] = ['R1', 'R2'].map(name => resistor(name));
const main = inBoard(R1);
const pad = (pin, x) => `<smtpad portHints={["pin${pin}"]} shape="rect" ` +
  `width="1mm" height="1mm" pcbX={${x}} />`;
const pads = pad(1, -1) + pad(2, 1);
const line = '<schematicline x1={0} y1={0} x2={1} y2={1} />';
const chip = (more, body = '') =>
  `<chip name="U1" footprint="soic8" ${more}>${body}</chip>`;
const landed = land =>
  `<resistor name="R1" resistance="1k" footprint={${land}} />`;
const paths = result => {
  assert.equal(result.status, 0, JSON.stringify(result.report));
  return Object.keys(describe(result.file('design.circuit.json'))).sort();
};

// The number of elements at the top, the first one and the lost ones.
for (const [name, source, found] of [
  ['a board and a part in a fragment', design(`<>${main}${R2}</>`),
    '2 elements .* only board and loses R2\\.'],
  ['a part before the board in a fragment', design(`<>${R2}${main}</>`),
    '2 elements .* only R2 and loses board, R1\\.'],
  ['two parts without a board', design(`<>${R1}${R2}</>`),
    '2 elements .* only R1 and loses R2\\.'],
  ['an array', `export default () => [${main}, ${R2}];`,
    '2 elements .* only board and loses R2\\.'],
  ['nested fragments',
    design(`<><>${main}</><><>${R2}</>${resistor('R3')}</></>`),
    '3 elements .* only board and loses R2, R3\\.'],
  ['a component that gives a fragment',
    design('<Two />', `const Two = () => <>${main}<group name="G">${R2
    }</group></>;`), '2 elements .* only board and loses G, R2\\.'],
  ['a context provider around two elements', design(
    `<Net.Provider value="A">${main}${R2}</Net.Provider>`,
    "import { createContext } from 'react';\nconst Net = createContext('');"),
  '2 elements .* only board and loses R2\\.'],
  ['two boards', design(`<>${main}${inBoard(R2)}</>`),
    '2 elements .* only board and loses board, R2\\.'],
  ['a text before the board', design(`<>{' '}${main}</>`),
    '2 elements .* only text " " and loses board, R1\\.'],
  ['a memo component with two elements', "import { memo } from 'react';\n" +
    `export default memo(() => <>${main}${R2}</>);`,
  '2 elements .* only board and loses R2\\.'],
  ['more parts than the message names', design(`<>${main}{Array.from(` +
    `{ length: 14 }, (_, i) => <net name={'N' + i} />)}</>`),
  '15 elements .* loses N0, N1, N2, N3, N4, N5, N6, N7, N8, N9 and 4 more\\.'],
  ['two pads in a fragment as a footprint', board(landed(`<>${pads}</>`)),
    '2 elements .* only smtpad and loses smtpad\\.'],
  ['two footprints in a fragment', board(landed(
    `<><footprint>${pad(1, 0)}</footprint><footprint>${pad(2, 0)
    }</footprint></>`)),
  '2 elements .* only footprint and loses footprint, smtpad\\.'],
  ['a footprint component that gives an array', design(inBoard(landed(
    '<Land />')), `const Land = (): any => [${pad(1, 0)}, ${pad(2, 0)}];`),
  '2 elements .* only smtpad and loses smtpad\\.'],
  ['two symbols in a fragment', board(chip(`symbol={<><symbol>${line
  }</symbol><symbol>${line}</symbol></>}`)),
  '2 elements .* only symbol and loses symbol, schematicline\\.'],
  ['two CAD models in a fragment', board(chip('cadModel={<>' +
    '<cadmodel modelUrl="a.step" /><cadmodel modelUrl="b.step" /></>}')),
  '2 elements .* only cadmodel and loses cadmodel\\.'],
]) {
  test(`refuse ${name} at the top, because only one stays`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message,
      new RegExp(`^design\\.tsx: ${found}`));
    assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
  });
}

for (const [name, source, expected] of [
  ['a fragment inside the board', board(`<>${R1}<>${R2}</></>`),
    ['/R1', '/R2']],
  ['a fragment with one element at the top', design(`<><>${main}</></>`),
    ['/R1']],
  ['null, false and empty children', design(`<>{null}{false}{undefined}${
    inBoard(`{null}${R1}{false}{undefined}{''}{' '}`)}{null}</>`), ['/R1']],
  ['one part without a board', design(R1), ['/R1']],
  ['a group as the top element', design(`<group name="G">${R1}${R2}</group>`),
    ['/R1', '/R2']],
  ['repeated keys', board("{['R1', 'R2'].map(name => <resistor key=\"a\" " +
    'name={name} resistance="1k" footprint="0603" />)}'), ['/R1', '/R2']],
  ['a fragment with one footprint',
    board(landed(`<><footprint>${pads}</footprint></>`)), ['/R1']],
  ['one symbol and one CAD model in fragments',
    board(chip(`symbol={<><symbol>${line}</symbol></>} ` +
      'cadModel={<><cadmodel modelUrl="a.step" /></>}')), ['/U1']],
  ['a memo component as the design',
    `import { memo } from 'react';\nexport default memo(() => ${main});`,
    ['/R1']],
  ['a forwardRef component as the design', "import { forwardRef } from " +
    `'react';\nexport default forwardRef(() => ${main});`, ['/R1']],
]) {
  test(`accept ${name}`, t => {
    assert.deepEqual(paths(build(t, source)), expected);
  });
}

for (const [name, source, found] of [
  ['a component that renders nothing', design('null'), /The design is empty\./],
  ['an element as the design', `export default ${main};`,
    /The default export is an element\. Export a component/],
  ['an object as the design', 'export default { a: 1 };',
    /The default export must be a component\./],
  ['a function between the parts', board(`${R1}{(() => ${R2}) as any}`),
    /Functions are not valid as a child/],
  ['a component that gives a function', component(
    `const Late: any = () => () => ${R2};`, '', `${R1}<Late />`),
  /Functions are not valid as a child/],
  ['a symbol between the parts', board(`${R1}{Symbol('x') as any}`),
    /Symbols are not valid as a child/],
]) {
  test(`refuse ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, found);
    assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
  });
}

// These designs pass the check of the top level. tscircuit still loses a part.
const change = (code, body = R1) =>
  `<group name="G" ref={(item: any) => { if (item) { ${code} } }}>${body
  }</group>`;
for (const [name, body, found] of [
  ['a part that the design removes again',
    change('item.remove(item.children[0]);', R1 + R2), 'did not take R1 into'],
  ['the content of a block that the design clears',
    change('item.children = [];', block('A', '', R1) + R2),
    'did not take R1, A, R2 into'],
  ['another name for a pin', chip("pinLabels={{ pin1: 'A' }}",
    '<port name="VCC" pinNumber={1} />'), 'did not take VCC into'],
  ['another alias for a pin', chip('',
    '<port name="pin1" pinNumber={1} aliases={["VCC"]} />'),
  'did not take pin1 into'],
  ['data on a repeated pin', chip('', '<port name="pin1" pinNumber={1} ' +
    'kicadPinMetadata={{ electricalType: "power_in" } as any} />'),
  'did not take pin1 into'],
  ['a pin of the board with the number of a pin of a part',
    `${R1}<port name="pin1" pinNumber={1} />`, 'did not take pin1 into'],
  ['pads in a list as a footprint',
    landed(`[${pad(1, -1)}, ${pad(2, 1)}] as any`),
    'R1 has an element in footprint that'],
  ['a second footprint', `<resistor name="R1" resistance="1k" footprint=` +
    `{<footprint>${pads}</footprint>}><footprint>${pads}</footprint>` +
    '</resistor>', 'R1 has an element in footprint that'],
  ['a second symbol', chip(`symbol={<symbol>${line}</symbol>}`,
    `<symbol>${line}</symbol>`), 'U1 has an element in symbol that'],
  ['a second CAD model', chip('cadModel={<cadmodel modelUrl="a.step" />}',
    '<cadmodel modelUrl="b.step" />'), 'U1 has an element in cadModel that'],
  ['a part in a property that does not exist', chip(`load={{ a: [${R2}] }}`),
    'U1 has an element in load that'],
  ['a part without a record', change('const [part] = item.children; ' +
    'part.doInitialCadExplosionCollisionCheck = () => { ' +
    'part.root.db.source_component.delete(part.source_component_id); };'),
  'no record for R1'],
  ['a net without a record', change('item.children[0].' +
    'doInitialSourceRender = () => {};', '<net name="N" />'),
  'no record for N'],
  ['a trace without a record', change('item.children[1].' +
    'doInitialSourceTraceRender = () => {};',
  `${R1}<trace name="W" from=".R1 .pin1" to="net.A" />`), 'no record for W'],
]) {
  test(`refuse ${name}, because it is not in the output`, t => {
    const result = build(t, board(body));
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message.includes(found),
      result.report.error.message);
    // The check after the render found it, so the output exists.
    assert.ok(readFileSync(result.file('builder-output.json')).length > 0);
  });
}

test('a repeated port is harmless when the pin has each of its names', t => {
  const port = more => `<port name="B" pinNumber={1} ${more} />`;
  const labels = "pinLabels={{ pin1: ['A', 'B'] }}";
  const read = body => {
    const result = build(t, board(body));
    assert.equal(result.status, 0, JSON.stringify(result.report));
    return readFileSync(result.file('design.circuit.json'), 'utf8');
  };
  const without = read(chip(labels));
  assert.equal(read(chip(labels, port('schX={1} direction="left"') +
    port('aliases={["A", "pin1"]}'))), without);
});

test('an error of tscircuit explains a part that it removed', t => {
  const result = build(t, board(R1 + R1.replace('10k', '1k')));
  assertRefused(result, 5, 'builder_error');
  assert.match(result.report.error.message, /same name already exists/);
});

// A new kind of component without a record is refused. This is the list of the
// kinds that have a record or only draw, place or route.
test('each supported kind of component is in the output or only layout', t => {
  const kinds = { antenna: '', battery: '', powersource: 'voltage="5V"',
    inductor: 'inductance="1uH"', capacitor: 'capacitance="1uF"', diode: '',
    crystal: 'frequency="8MHz" loadCapacitance="10pF"', led: '',
    resonator: 'frequency="8MHz" loadCapacitance="10pF"', connector: '',
    switch: 'type="spst"', jumper: '', pinout: '' };
  const parts = Object.entries(kinds).map(([kind, more], i) =>
    `<${kind} name="X_${kind}" footprint="0603" ${more} pcbX={${
      (i % 5) * 8 - 16}} pcbY={${Math.floor(i / 5) * 8 - 12}} />`);
  const layout = `<silkscreentext text="x" pcbY={17} />${line}` +
    '<schematictext text="x" /><pcbnotetext text="x" />' +
    '<fabricationnotetext text="y" /><hole diameter="1mm" pcbX={27} />' +
    '<cadmodel modelUrl="a.step" /><schematicsheet name="s1" />' +
    '<netlabel net="A" connection="X_led.pin1" />' +
    '<copperpour connectsTo="net.A" layer="top" />';
  const result = build(t, board(parts.join('') + layout));
  assert.deepEqual(paths(result),
    Object.keys(kinds).map(kind => `/X_${kind}`).sort());
  const raw = readJson(result.file('builder-output.json'));
  const kept = readJson(result.file('design.circuit.json'));
  for (const type of ['source_component', 'source_port', 'source_net',
    'source_trace', 'source_group']) {
    const count = rows => rows.filter(row => row.type === type).length;
    assert.ok(count(raw) > 0, type);
    assert.equal(count(kept), count(raw), type);
  }
});

test('a pin label that tscircuit leaves out gives a warning', t => {
  const result = build(t, board(chip("pinLabels={{ pin1: 'IN+' }}")));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const [warning, ...more] = result.report.warnings;
  assert.deepEqual(more, []);
  assert.equal(warning.reason, 'builder_ignored_property');
  assert.match(warning.message, /^\/U1: Invalid pin label: pin1 = 'IN\+'/);
  assert.ok(result.stderr.includes(`warning: ${warning.message}\n`));
});
