// Real tscircuit builds in the sandbox, checked by the installed copperline.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { existsSync, readFileSync, readdirSync, writeFileSync, mkdirSync }
  from 'node:fs';
import { join } from 'node:path';
import test from 'node:test';
import { adapterRoot, board, build, copperline, describe, designPath, inspect,
  readJson, runAdapter, workspace, here } from './helpers.mjs';

const follower = readFileSync(designPath('dual-follower.tsx'), 'utf8');
const units = ['--units', designPath('dual-follower.units.json')];
const resistor = (name, more = '') =>
  `<resistor name="${name}" resistance="10k" footprint="0603" ${more} />`;

function replaceOnce(text, from, to) {
  assert.equal(text.split(from).length, 2, `"${from}" must occur once`);
  return text.replace(from, to);
}

function assertRefused(result, status, reason) {
  assert.equal(result.report.ok, false);
  assert.equal(result.report.error.reason, reason, JSON.stringify(result.report));
  assert.equal(result.status, status);
  assert.ok(result.report.error.recovery.length > 0);
  if (result.out) {
    assert.equal(existsSync(result.file('design.circuit.json')), false,
      'A refused build must not leave a design');
  }
}

test('the fixture matches the independent expected result', t => {
  const result = build(t, follower, units);
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const actual = describe(result.file('design.circuit.json'));
  const expected = readJson(join(here, 'expected', 'dual-follower.json'));
  assert.deepEqual(Object.keys(actual).sort(), Object.keys(expected).sort());
  for (const [path, want] of Object.entries(expected)) {
    const have = actual[path];
    assert.equal(have.part, want.part, path);
    assert.equal(have.resistance, want.resistance, path);
    assert.deepEqual(have.units, want.units, path);
    assert.deepEqual(Object.keys(have.pins), Object.keys(want.pins), path);
    for (const [pin, [net, hint]] of Object.entries(want.pins)) {
      assert.equal(have.pins[pin].net, net, `${path} pin ${pin}`);
      assert.ok(have.pins[pin].hints.includes(hint), `${path} pin ${pin}`);
    }
  }
  assert.equal(result.report.engine.status, 'PASS');
});

test('raw output, diagnostics and hashes stay available', t => {
  const result = build(t, follower, units);
  assert.deepEqual(readdirSync(result.out).sort(), ['builder-output.json',
    'builder-stderr.log', 'builder-stdout.log', 'design.circuit.json',
    'report.json']);
  const raw = readJson(result.file('builder-output.json'));
  assert.ok(raw.some(row => row.type === 'pcb_board'));
  assert.deepEqual(result.report.builder.warnings,
    raw.filter(row => row.type.endsWith('_warning')));
  assert.ok(result.report.builder.warnings.length > 0);
  assert.deepEqual(readJson(result.file('report.json')), result.report);
  assert.equal(result.report.builder.circuit_json_writer,
    '@tscircuit/core@0.0.2536');
});

test('two builds of one design are byte-identical', t => {
  const [first, second] = [build(t, follower, units), build(t, follower, units)];
  for (const name of ['builder-output.json', 'design.circuit.json']) {
    assert.deepEqual(readFileSync(first.file(name)),
      readFileSync(second.file(name)), name);
  }
});

test('prebuilt builder output gives the same design without execution', t => {
  const result = build(t, follower, units);
  const out = join(workspace(t), 'out');
  const prebuilt = runAdapter(['normalize', '--circuit-json',
    result.file('builder-output.json'), '--out', out, ...units,
    '--copperline', copperline()]);
  assert.equal(prebuilt.status, 0, JSON.stringify(prebuilt.report));
  assert.deepEqual(readFileSync(join(out, 'design.circuit.json')),
    readFileSync(result.file('design.circuit.json')));
});

test('a change in one channel changes only that pin', t => {
  const changed = replaceOnce(follower,
    '<trace from=".RIGHT .R2 .pin1" to="net.BIAS_B" />',
    '<trace from=".RIGHT .R2 .pin1" to="net.BIAS_A" />');
  const before = describe(build(t, follower, units).file('design.circuit.json'));
  const after = describe(build(t, changed, units).file('design.circuit.json'));
  assert.equal(before['/RIGHT/R2'].pins[1].net, 'BIAS_B');
  assert.equal(after['/RIGHT/R2'].pins[1].net, 'BIAS_A');
  after['/RIGHT/R2'].pins[1].net = 'BIAS_B';
  assert.deepEqual(after, before);
});

test('an earlier part does not change the identities of the others', t => {
  const changed = replaceOnce(follower, '<Divider name="LEFT" />',
    `${resistor('R9')}<Divider name="LEFT" />`);
  const ids = source => inspect(build(t, source, units)
    .file('design.circuit.json')).pins
    .filter(pin => !pin.source_port_id.startsWith('R9'))
    .map(pin => [pin.instance_path, pin.source_component_id,
      pin.source_port_id, pin.net]);
  assert.deepEqual(ids(changed), ids(follower));
});

test('local nets of nested blocks stay separate', t => {
  const channel = name => `<subcircuit name="${name}">` +
    `${resistor('R1', "connections={{pin1:'net.V5',pin2:'net.MID'}}")}` +
    `${resistor('R2', "connections={{pin1:'net.MID'}}")}</subcircuit>`;
  const result = build(t, board(channel('LEFT') + channel('RIGHT') +
    resistor('R9', "connections={{pin1:'net.V5'}}")));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const names = inspect(result.file('design.circuit.json')).nets
    .map(net => [net.name, net.pins.length]);
  assert.deepEqual(names, [['/LEFT/MID', 2], ['/LEFT/V5', 1],
    ['/RIGHT/MID', 2], ['/RIGHT/V5', 1], ['V5', 1]]);
});

test('a named plain group is part of the path and shares the board nets', t => {
  const result = build(t, board(`<group name="G">${resistor('R1',
    "connections={{pin1:'net.V5',pin2:'net.MID'}}")}</group>` +
    resistor('R2', "connections={{pin1:'net.V5'}}")));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const graph = inspect(result.file('design.circuit.json'));
  assert.deepEqual(graph.components.map(part => part.instance_path +
    ':' + part.display_reference).sort(), ['/:R2', '/G:R1']);
  assert.deepEqual(graph.nets.map(net => [net.name, net.pins.length]),
    [['MID', 1], ['V5', 2]]);
});

test('the report keeps choices that the design file cannot hold', t => {
  const result = build(t, board(
    '<diode name="D1" footprint="sod123" variant="zener" ' +
    `connections={{pin1:'net.A'}} />` +
    '<chip name="U1" footprint="soic8" noConnect={["pin3"]} />' +
    '<schematictext text="Fit after test" schX={0} schY={0} />'));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.dropped_choices, [
    { component: '/D1', footprint: ['sod123'],
      symbol: ['zener_diode_right'] },
    { component: '/U1', footprint: ['soic8'] }]);
  assert.deepEqual(result.report.no_connects, [{ component: '/U1', pin: 3 }]);
  assert.deepEqual(result.report.drawing_notes, ['Fit after test']);
});

test('a chip without a unit mapping is reported as an assumption', t => {
  const result = build(t, follower);
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.assumptions,
    [{ component: '/U1', assumption: 'one_unit' }]);
});

for (const [name, source, status, reason] of [
  ['a trace to a pin that does not exist',
    board(resistor('R1') + '<trace from=".R1 .pin9" to="net.A" />'),
    5, 'builder_error'],
  ['a trace to a part that does not exist',
    board(resistor('R1') + '<trace from=".R7 .pin1" to="net.A" />'),
    5, 'builder_error'],
  ['an unknown footprint',
    board('<resistor name="R1" resistance="1k" footprint="zzz99" />'),
    5, 'builder_error'],
  ['a repeated name in one block',
    board(resistor('R1') + resistor('R1')), 5, 'builder_error'],
  ['a value that the builder silently turns into NaN',
    board('<resistor name="R1" resistance="banana" footprint="0603" />'),
    2, 'invalid_value'],
  ['a group without a name', board(`<group>${resistor('R1')}</group>`),
    2, 'unsupported_hierarchy'],
  ['a part without a name',
    board('<resistor resistance="1k" footprint="0603" />'),
    2, 'invalid_name'],
  ['a trace between two pins without a net',
    board(resistor('R1') + resistor('R2') +
      '<trace from=".R1 .pin1" to=".R2 .pin1" />'), 2,
    'unsupported_connection'],
  ['one pin on two nets',
    board(resistor('R1') + '<trace from=".R1 .pin1" to="net.A" />' +
      '<trace from=".R1 .pin1" to="net.B" />'), 2, 'unsupported_connection'],
  ['pins that the part connects internally',
    board('<chip name="U1" footprint="soic8" ' +
      "internallyConnectedPins={[['pin1','pin2']]} />"), 2,
    'unsupported_construct'],
  ['two sibling blocks with one name',
    board(['R1', 'R2'].map(name => `<subcircuit name="A">${resistor(name,
      "connections={{pin1:'net.MID'}}")}</subcircuit>`).join('')), 2,
    'duplicate_identity'],
  ['a part that is not fitted',
    board(resistor('R1', 'doNotPlace')), 2, 'unsupported_construct'],
  ['a block that is not fitted',
    board(`<group name="G" doNotPlace>${resistor('R1')}</group>`), 2,
    'invalid_design'],
  ['a block outside the parts list',
    board(`<group name="G" bomDisabled>${resistor('R1')}</group>`), 2,
    'invalid_design'],
  ['a footprint outside the parts list',
    board(resistor('R1', 'kicadFootprintMetadata=' +
      '{{attributes:{exclude_from_bom:true}}}')), 2, 'unsupported_construct'],
  ['a connected pin that must stay open',
    board('<chip name="U1" footprint="soic8" noConnect={["pin3"]} ' +
      `connections={{pin3:'net.A'}} />`), 2, 'unsupported_connection'],
  ['a pin label that is the number of another pin',
    board(`<chip name="U1" footprint="soic8" pinLabels={{pin1:'2'}} />`), 2,
    'unmapped_pin'],
  ['a component that throws',
    'const Oops = () => { throw new Error("intentional"); };\n' +
      board('<Oops />'), 5, 'builder_failed'],
  ['a syntax error', 'export default () => (<board', 2, 'invalid_design'],
  ['a missing default export', 'export const x = 1;', 2, 'invalid_design'],
  ['an import outside the subset',
    `import fs from 'node:fs';\n${board('')}\nfs.existsSync('/');`, 2,
    'invalid_design'],
  ['an exit with status 0 and no output',
    `process.exit(0);\n${board('')}`, 5, 'builder_failed'],
]) {
  test(`refuse ${name}`, t => {
    assertRefused(build(t, source), status, reason);
  });
}

// tscircuit renders a block with one of these properties apart from the design
// and builds a reduced copy of it. The copy loses states without a message.
const cached = '_subcircuitCachingEnabled';
const block = (name, more, body = resistor('R1')) =>
  `<subcircuit name="${name}" ${more}>${body}</subcircuit>`;
const wholeBoard = (more, body = resistor('R1')) =>
  'export default () => (<board width="60mm" height="40mm" routingDisabled ' +
  `${more}>${body}</board>);\n`;
const exported = '[{ type: "source_component", source_component_id: "s0", ' +
  'ftype: "simple_resistor", name: "R1", resistance: 1000 }]';

for (const [name, source, found] of [
  ['circuitJson on the board', wholeBoard(`circuitJson={${exported}}`, ''),
    'board has circuitJson'],
  ['caching on the board', wholeBoard(cached), `board has ${cached}`],
  ['circuitJson on a subcircuit',
    board(block('A', `circuitJson={${exported}}`, '')), 'A has circuitJson'],
  ['caching on a subcircuit', board(block('A', cached)), `A has ${cached}`],
  ['circuitJson in a nested subcircuit',
    board(block('A', '', block('B', `circuitJson={${exported}}`, ''))),
    'B has circuitJson'],
  ['caching in a nested subcircuit',
    board(block('A', '', block('B', cached))), `B has ${cached}`],
  ['circuitJson from a function component',
    `const Copy = props => (<subcircuit {...props} />);\n${
      board(`<Copy name="A" circuitJson={${exported}} />`)}`,
    'A has circuitJson'],
  ['caching from a function component',
    `const Fast = props => (<subcircuit ${cached} {...props} />);\n${
      board(`<Fast name="A">${resistor('R1')}</Fast>`)}`, `A has ${cached}`],
  ['caching that a group gives to its blocks',
    board(`<group subcircuit name="G" ${cached}>${block('A', '')}</group>`),
    `G has ${cached}`],
  ['caching on a mounted board',
    board(`<mountedboard name="M" ${cached}>${resistor('R1')}</mountedboard>`),
    `M has ${cached}`],
  ['caching on a breakout',
    board(`<breakout name="K" ${cached}>${resistor('R1')}</breakout>`),
    `K has ${cached}`],
  ['caching on a panel',
    `export default () => (<panel ${cached}><board width="9mm" height="9mm" ` +
      `routingDisabled>${resistor('R1')}</board></panel>);`,
    `panel has ${cached}`],
  ['circuitJson on a group, which ignores it',
    board(`<group subcircuit name="G" circuitJson={${exported}} />`),
    'G has circuitJson'],
  ['an empty circuitJson', board(block('A', 'circuitJson={[]}', '')),
    'A has circuitJson'],
  ['circuitJson that is not a list', board(block('A', 'circuitJson={0}', '')),
    'A has circuitJson'],
  ['caching that is off', board(block('A', `${cached}={false}`)),
    `A has ${cached}`],
  ['caching that is a text', board(block('A', `${cached}="yes"`)),
    `A has ${cached}`],
  ['caching around a block outside the parts list', board(block('A', cached,
    `${resistor('R2')}<group name="G" bomDisabled>${resistor('R1')}</group>`)),
  `A has ${cached}`],
  ['caching around a part outside the parts list', board(block('A', cached,
    resistor('R1', 'manufacturerPartNumber="X1" kicadFootprintMetadata=' +
      '{{attributes:{exclude_from_bom:true}}}'))), `A has ${cached}`],
  ['caching around a trace to a missing pin', board(block('A', cached,
    `${resistor('R1')}<trace from=".R1 .pin9" to="net.A" />`)),
  `A has ${cached}`],
  ['caching around two blocks with one local net name',
    board(block('A', cached, ['B', 'C'].map(name => block(name, '',
      resistor('R1', "connections={{pin1:'net.MID'}}"))).join(''))),
    `A has ${cached}`],
]) {
  test(`refuse ${name} before the design is rendered`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message.includes(`design.tsx: ${found}.`),
      result.report.error.message);
    assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
  });
}

for (const [name, source, found] of [
  ['puts circuitJson into a footprint',
    board('<resistor name="R1" resistance="1k" footprint={' +
      '<footprint circuitJson={[]}><smtpad portHints={["pin1"]} shape="rect" ' +
      'width="1mm" height="1mm" /></footprint>} />'),
    /footprint has circuitJson/],
  ['hides the property', board(`<subcircuit name="A" ${cached} ref={item => ` +
    `{ if (item) item.props = { name: 'A' }; }}>${resistor('R1')}</subcircuit>`),
    /A was rendered apart/],
  ['sets the platform', board(block('A', 'ref={item => { if (!item) return; ' +
    'const own = item.doInitialReactSubtreesRender; ' +
    'item.doInitialReactSubtreesRender = function () { ' +
    `this.root.setPlatform({ ${cached}: true }); ` +
    'return own?.call(this); }; }}')), /board was rendered apart/],
]) {
  test(`refuse after the render when the design ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, found);
    // The guard after the render found it, so the output exists.
    assert.ok(readFileSync(result.file('builder-output.json')).length > 0);
  });
}

test('a value without a record gives a warning by part path', t => {
  const led = (name, more) =>
    `<led name="${name}" footprint="0603" ${more} />`;
  const result = build(t, board(block('A', '',
    resistor('R1', 'tolerance="1%" powerRating="0.25W"') +
      led('D1', 'laser')) + resistor('R2') + led('D2', 'laser={false}')));
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.warnings.filter(item =>
    item.reason === 'property_without_record'), [['R1', 'tolerance'],
    ['R1', 'powerRating'], ['D1', 'laser']].map(([part, property]) => ({
    reason: 'property_without_record', message: `/A/${part} has ${property}. ` +
      'tscircuit writes no record for it, so the design file does not have ' +
      'it.' })));
  assert.match(result.stderr, /warning: \/A\/R1 has tolerance\./);
  assert.match(result.stderr, /warning: \/A\/D1 has laser\./);
});

// tscircuit renders a design once and ignores each later change of React.
const component = (head, body, parts) =>
  `${head}\nexport default () => { ${body}\nreturn (<board width="60mm" ` +
  `height="40mm" routingDisabled>${parts}</board>); };\n`;
const later = (effect, parts) => component(
  `import { useState, ${effect} } from 'react';`,
  `const [on, set] = useState(false); ${effect}(() => set(true), []);`, parts);
const oneState = 'React.useState(0);';
const plain = resistor('R1');

for (const [name, source, found] of [
  ['an effect that adds a part',
    later('useEffect', `${plain}{on && ${resistor('R2')}}`), 'useState'],
  ['an effect that changes a resistance', later('useEffect',
    `<resistor name="R1" resistance={on ? '1k' : '10k'} footprint="0603" />`),
  'useState'],
  ['an effect that changes a net', later('useEffect',
    resistor('R1', "connections={{ pin1: on ? 'net.B' : 'net.A' }}")),
  'useState'],
  ['an effect that sets doNotPlace',
    later('useEffect', resistor('R1', 'doNotPlace={on}')), 'useState'],
  ['an effect that removes a part',
    later('useEffect', `${plain}{!on && ${resistor('R2')}}`), 'useState'],
  ['a layout effect', later('useLayoutEffect',
    `${plain}{on && ${resistor('R2')}}`), 'useState'],
  ['a state without an effect', component("import React from 'react';",
    oneState, plain), 'useState'],
  ['an effect without a state', component("import { useEffect } from 'react';",
    'useEffect(() => {});', plain), 'useEffect'],
  ['Suspense', component("import { Suspense } from 'react';", '',
    `<Suspense fallback={${resistor('R9')}}>${plain}</Suspense>`), 'Suspense'],
  ['a class component', component("import React from 'react';\nclass Part " +
    `extends React.Component { render() { return ${plain}; } }`, '',
  '<Part />'), 'Component'],
  ...['PureComponent', 'StrictMode', 'lazy', 'use', 'useReducer', 'useId',
    'useDeferredValue', 'useTransition', 'startTransition',
    'useSyncExternalStore', 'useInsertionEffect', 'useImperativeHandle',
    'useOptimistic', 'useActionState', 'act', 'notInReact',
    '__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE']
    .map(item => [`a read of ${item}`,
      component("import React from 'react';", `void React.${item};`, plain),
      item]),
  ['a hook from a named import with another name', component(
    "import { useState as keep } from 'react';", 'keep(0);', plain),
  'useState'],
  ['a hook from a namespace import', component(
    "import * as React from 'react';", oneState, plain), 'useState'],
  ['a hook from both import forms', component(
    "import React, { useMemo } from 'react';", `useMemo(() => 1, []); ${
      oneState}`, plain), 'useState'],
  ['a hook from the default of a namespace', component(
    "import * as All from 'react'; const React = (All as any).default;",
    oneState, plain), 'useState'],
  ['a hook from require', component("const React = require('react');",
    oneState, plain), 'useState'],
  ['a hook from import()', component(
    "import('react').then(React => React.useState);", '', plain), 'useState'],
  ['a hook that the design catches', component("import React from 'react';",
    `try { ${oneState} } catch {}`, plain), 'useState'],
  ['a hook of tscircuit', component(
    "import { useRenderedCircuit } from 'tscircuit';",
    'useRenderedCircuit(null as any);', plain), 'useRenderedCircuit'],
  ['a hook of @tscircuit/core', component(
    "import * as core from '@tscircuit/core';",
    'core.useRenderedCircuit(null as any);', plain), 'useRenderedCircuit'],
  ['a name that the JSX module does not have', component(
    "import * as jsx from 'react/jsx-runtime';", 'void (jsx as any).jsxDEV;',
    plain), 'jsxDEV'],
]) {
  test(`refuse ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message.startsWith(`design.tsx: "${found}" ` +
      'of "'), result.report.error.message);
    assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
  });
}

for (const name of ['react/jsx-dev-runtime', 'react/compiler-runtime',
  'react/index.js', 'react-dom', 'react-reconciler', 'jscad-fiber']) {
  test(`refuse an import of ${name}`, t => {
    const result = build(t, component(`import * as all from '${name}';`,
      'void all;', plain));
    assertRefused(result, 2, 'invalid_design');
    assert.equal(result.report.error.message, `design.tsx: Import "${name}" ` +
      'is not in the supported subset.');
  });
}

// These designs do not read a refused name of a module. The check of the
// rendered tree must find them.
const hidden = 'const React = (process as any).getBuiltinModule("module")' +
  '.createRequire("/app/builder/run.mjs")("react");';
const late = `const Late = async () => ${resistor('R2')};`;
for (const [name, source, found] of [
  ['a hidden effect that adds a part', component(hidden,
    'const [on, set] = React.useState(false); ' +
      'React.useEffect(() => set(true), []);',
    `${plain}{on && ${resistor('R2')}}`), /uses useState/],
  ['a hidden effect that removes a part', component(hidden,
    'const [on, set] = React.useState(false); ' +
      'React.useEffect(() => set(true), []);',
    `${plain}{!on && ${resistor('R2')}}`), /uses useState/],
  ['a hidden effect in a footprint', component(`${hidden}\nconst Land = () => ` +
    '{ React.useEffect(() => {}); return <footprint><smtpad portHints=' +
    '{["pin1"]} shape="rect" width="1mm" height="1mm" /></footprint>; };', '',
  '<resistor name="R1" resistance="1k" footprint={<Land />} />'),
  /Land uses useEffect/],
  ['a hidden hook in memo', component(`${hidden}\nconst Part = React.memo(` +
    `() => { React.useState(0); return ${plain}; });`, '',
  `${resistor('R2')}<Part />`),
  /uses useState/],
  ['a hidden Suspense', component(hidden, '',
    `<React.Suspense fallback={null}>${plain}</React.Suspense>`),
  /special React element/],
  ['a hidden StrictMode', component(hidden, '',
    `<React.StrictMode>${plain}</React.StrictMode>`), /special React element/],
  ['a class component of its own', component('function Part(this: any) {}\n' +
    'Part.prototype.isReactComponent = {};\nPart.prototype.render = ' +
    `function () { return ${plain}; };`, '', '<Part />'),
  /Part is a class component/],
  ['an async component', component(late, '', `${plain}<Late />`),
    /waits for a promise/],
  ['an async design', `export default async () => (<board>${plain}</board>);`,
    /waits for a promise/],
  ['a component that throws a promise', component('const Late = () => ' +
    '{ throw new Promise(() => {}); };', '', `${plain}<Late />`),
  /waits for a promise/],
  ['a promise between the parts', component('', '',
    `${plain}{Promise.resolve(${resistor('R2')}) as any}`),
  /waits for a promise/],
  ['an async footprint', component('const Land = async () => <footprint />;',
    '', '<resistor name="R1" resistance="1k" footprint={<Land />} />'),
  /waits for a promise/],
  ['await outside a function', `const v = await Promise.resolve('1k');\n${
    board(plain)}`, /await is only valid/],
  ...['setTimeout', 'setInterval', 'setImmediate', 'queueMicrotask']
    .map(timer => [timer, component(`let v = '1k'; ${timer}(() => { v = ` +
      "'2k'; });", '', plain), new RegExp(`${timer} is not in the`)]),
]) {
  test(`refuse ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, found);
    assert.match(result.report.error.message, /^design\.tsx: [^\n]+$/);
  });
}

test('pure React works in each import form', t => {
  const result = build(t, `import React, { Children, Fragment, cloneElement,
    createContext, forwardRef, isValidElement, memo, useCallback, useContext,
    useMemo, useRef } from 'react';
  import * as All from 'react';
  import type { ReactNode } from 'react';
  import { createElement, sel, useResistor } from 'tscircuit';
  const { createElement: make } = require('react');
  const Net = createContext('DEFAULT');
  const Leaf = memo(({ name }: { name: string }) => {
    const net = useContext(Net);
    const pins = useMemo(() => ({ pin1: 'net.' + net }), [net]);
    const land = useCallback(() => '0603', []);
    const value = useRef('1k');
    return <resistor name={name} resistance={value.current}
      footprint={land()} connections={pins} />;
  });
  const Link = forwardRef((props: any, ref: any) =>
    <resistor ref={ref} footprint="0603" {...props} />);
  const Same = ({ children }: { children: ReactNode }) => <Fragment>
    {Children.map(children, child => isValidElement(child)
      ? cloneElement(child as any, { resistance: '5k' }) : child)}</Fragment>;
  export default () => {
    const R8 = useResistor('R8', { resistance: '8k', footprint: '0603' });
    return (<board width="60mm" height="40mm" routingDisabled>
      <Net.Provider value="A"><Leaf name="R1" /></Net.Provider>
      <All.Fragment><Leaf name="R2" /></All.Fragment>
      <Net.Consumer>{net => <Link name="R3" resistance="3k"
        connections={{ pin1: 'net.' + net, pin2: sel.net.B }} />}</Net.Consumer>
      <Same><Link name="R4" resistance="1k" /></Same>
      {React.createElement('resistor',
        { name: 'R5', resistance: '6k', footprint: '0603' } as any)}
      {make('resistor', { name: 'R6', resistance: '6k', footprint: '0603' })}
      {createElement('resistor',
        { name: 'R7', resistance: '7k', footprint: '0603' } as any)}
      <R8 pin1="net.A" />
    </board>);
  };`);
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const parts = describe(result.file('design.circuit.json'));
  assert.deepEqual(Object.entries(parts).map(([path, part]) =>
    [path, part.resistance, part.pins[1].net, part.pins[2].net]).sort(), [
    ['/R1', 1000, 'A', null], ['/R2', 1000, 'DEFAULT', null],
    ['/R3', 3000, 'DEFAULT', 'B'], ['/R4', 5000, null, null],
    ['/R5', 6000, null, null], ['/R6', 6000, null, null],
    ['/R7', 7000, null, null], ['/R8', 8000, 'A', null]]);
});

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

for (const [name, reference] of [['V+', 'net.V+'], ['V-', 'net.V-'],
  ['3V3', 'net.3V3']]) {
  test(`tscircuit refuses the net name ${name}`, t => {
    const result = build(t, board(
      resistor('R1', `connections={{pin1:'${reference}'}}`)));
    assertRefused(result, 5, result.report.error.reason);
    assert.match(result.report.error.message, /[Nn]et name/);
  });
}

test('parts and blocks can have + and - in the name', t => {
  const result = build(t, board(block('A+', '', resistor('R-1',
    "connections={{pin1:'net.V_P'}}"))));
  assert.equal(result.status, 0, JSON.stringify(result.report));
});

test('a failed build keeps its diagnostics and no substitute data', t => {
  const result = build(t,
    'console.log("before"); throw new Error("intentional");');
  assertRefused(result, 5, 'builder_failed');
  assert.equal(readFileSync(result.file('builder-stdout.log'), 'utf8'),
    'before\n');
  assert.match(readFileSync(result.file('builder-stderr.log'), 'utf8'),
    /Error: intentional/);
  assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
});

test('builder errors appear in full in the report', t => {
  const result = build(t,
    board(resistor('R1') + '<trace from=".R1 .pin9" to="net.A" />'));
  const raw = readJson(result.file('builder-output.json'));
  assert.deepEqual(result.report.builder.errors,
    raw.filter(row => 'error_type' in row));
  assert.equal(result.report.builder.errors.length, 1);
});

test('an existing output directory is refused and not changed', t => {
  const work = workspace(t);
  const out = join(work, 'out');
  mkdirSync(out);
  writeFileSync(join(out, 'design.circuit.json'), 'earlier result');
  const result = runAdapter(['build', '--design',
    designPath('dual-follower.tsx'), '--out', out]);
  assert.equal(result.report.error.reason, 'output_exists');
  assert.equal(result.status, 2);
  assert.deepEqual(readdirSync(out), ['design.circuit.json']);
  assert.equal(readFileSync(join(out, 'design.circuit.json'), 'utf8'),
    'earlier result');
});

test('an output path without a parent is refused before the build', t => {
  const out = join(workspace(t), 'missing', 'out');
  assertRefused(runAdapter(['build', '--design',
    designPath('dual-follower.tsx'), '--out', out]), 2, 'invalid_output');
});

test('changed packages are refused before a build', t => {
  const copy = workspace(t);
  mkdirSync(join(copy, 'node_modules'));
  const run = () => runAdapter(['build', '--design',
    designPath('dual-follower.tsx'), '--out', join(copy, 'out'),
    '--packages', copy]);
  assertRefused(run(), 7, 'packages_missing');
  const installed = readJson(
    join(adapterRoot, 'node_modules', '.package-lock.json'));
  installed.packages['node_modules/@tscircuit/core'].integrity = 'sha512-other';
  writeFileSync(join(copy, 'node_modules', '.package-lock.json'),
    JSON.stringify(installed));
  assertRefused(run(), 7, 'packages_mismatch');
  assert.equal(existsSync(join(copy, 'out')), false);
});

test('the engine decision is not claimed when no engine ran', t => {
  const out = join(workspace(t), 'out');
  const result = runAdapter(['build', '--design',
    designPath('dual-follower.tsx'), '--out', out, ...units]);
  assert.equal(result.status, 0);
  assert.equal(result.report.engine.status, 'NOT CHECKED');
  assert.deepEqual(result.report.warnings.map(item => item.reason),
    ['engine_not_checked']);
  assert.match(result.stderr, /^warning: .*not checked/i);
});

/** Convert a small hand-written export, which needs no isolation. */
function convert(t, change = () => {}, extra = [], environment = process.env) {
  const work = workspace(t);
  const rows = [
    { type: 'source_group', source_group_id: 'g0', subcircuit_id: 's0' },
    { type: 'source_component', source_component_id: 'c1', name: 'R1',
      ftype: 'simple_resistor', resistance: 100, source_group_id: 'g0' },
    { type: 'source_port', source_port_id: 'p1', source_component_id: 'c1',
      name: 'pin1', pin_number: 1, port_hints: ['pin1'], subcircuit_id: 's0' },
  ];
  change(rows);
  const input = join(work, 'export.json');
  writeFileSync(input, JSON.stringify(rows));
  const out = join(work, 'out');
  const args = ['normalize', '--circuit-json', input, '--out', out, ...extra];
  return { ...runAdapter(args, environment), out, args,
    file: name => join(out, name) };
}
const engine = () => ['--copperline', copperline()];

test('a checked result has no warning', t => {
  const result = convert(t, undefined, engine());
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.equal(result.report.engine.status, 'PASS');
  assert.deepEqual(result.report.warnings, []);
  assert.equal(result.stderr, '');
});

test('a builder warning about an open pin is a warning of the conversion', t => {
  const result = convert(t, rows => rows.push(
    { type: 'source_pin_missing_trace_warning', source_component_id: 'c1',
      source_port_id: 'p1', message: 'Port pin1 is open' },
    { type: 'source_refdes_convention_warning', source_component_id: 'c1',
      message: 'other' }), engine());
  assert.equal(result.status, 0, JSON.stringify(result.report));
  assert.deepEqual(result.report.warnings, [{ reason: 'builder_connectivity',
    message: '/R1: Port pin1 is open' }]);
  assert.equal(result.stderr, 'warning: /R1: Port pin1 is open\n');
});

test('a field that the engine does not know makes the run fail', t => {
  const result = convert(t, rows => { rows[1].new_field = 1; }, engine());
  assertRefused(result, 2, 'engine_refused');
  assert.match(result.report.error.message, /unsupported_construct/);
  assert.deepEqual(readdirSync(result.out), ['report.json']);
});

for (const [name, extra] of [
  ['an empty unit mapping path', ['--units', '']],
  ['an empty engine path', ['--copperline', '']],
  ['an empty package path', ['--packages', '']],
  ['a package path without a build', ['--packages', adapterRoot]],
  ['two engine paths', ['--copperline', 'a', '--copperline', 'b']],
]) {
  test(`refuse ${name}`, t => {
    const result = convert(t, undefined, extra);
    assertRefused(result, 2, 'usage');
    assert.equal(existsSync(result.out), false);
  });
}

test('an engine that refuses the design makes the run fail', t => {
  const work = workspace(t);
  const design = join(work, 'design.tsx');
  writeFileSync(design, follower);
  const out = join(work, 'out');
  const result = runAdapter(['build', '--design', design, '--out', out,
    '--copperline', '/usr/bin/false']);
  assertRefused({ ...result, out, file: name => join(out, name) }, 5,
    'engine_failed');
});

// A write or a rename in the output directory fails, or the process ends, at
// the file with this name. Each other call works.
const fault = `import fs from 'node:fs';
import { syncBuiltinESMExports } from 'node:module';
import { basename, dirname } from 'node:path';
const { FAULT_FILE, FAULT_OUT, FAULT_KIND } = process.env;
const { writeFileSync, renameSync } = fs;
const hit = path => dirname(String(path)) === FAULT_OUT &&
  basename(String(path)).startsWith(FAULT_FILE);
const fail = syscall => {
  if (FAULT_KIND.startsWith('kill')) process.kill(process.pid, 'SIGKILL');
  throw Object.assign(new Error('ENOSPC: no space left on device'),
    { code: 'ENOSPC', syscall });
};
let failed = false;
fs.writeFileSync = (path, data, ...more) => {
  if (failed || !hit(path) || FAULT_KIND.endsWith('rename')) {
    return writeFileSync(path, data, ...more);
  }
  failed = true;
  writeFileSync(path, data.slice(0, data.length / 2), ...more);
  return fail('write');
};
fs.renameSync = (from, to) => {
  if (failed || !hit(to) || !FAULT_KIND.endsWith('rename')) {
    return renameSync(from, to);
  }
  failed = true;
  return fail('rename');
};
syncBuiltinESMExports();
`;
const outputs = ['builder-output.json', 'builder-stdout.log',
  'builder-stderr.log', 'report.json', 'design.circuit.json'];

for (const kind of ['write', 'rename', 'kill', 'kill-rename']) {
  for (const name of outputs) {
    test(`a ${kind} failure at ${name} leaves no result that looks complete`,
      t => {
        const work = workspace(t);
        const [design, out, loader] = ['design.tsx', 'out', 'fault.mjs']
          .map(file => join(work, file));
        writeFileSync(design, board(resistor('R1')));
        writeFileSync(loader, fault);
        const child = spawnSync(process.execPath, [`--import=${loader}`,
          join(adapterRoot, 'adapter.mjs'), 'build', '--design', design,
          '--out', out], { encoding: 'utf8', env: { ...process.env,
          FAULT_FILE: name, FAULT_OUT: out, FAULT_KIND: kind } });
        const files = readdirSync(out);
        assert.ok(!files.includes('design.circuit.json'), files.join());
        if (kind.startsWith('kill')) {
          assert.equal(child.signal, 'SIGKILL');
          assert.ok(!files.includes(name), 'a partial file has a final name');
          // The one state in which a report of success has no design: the kill
          // came between the two last renames.
          const between = kind === 'kill-rename' &&
            name === 'design.circuit.json';
          assert.equal(files.includes('report.json'), between);
          if (between) {
            assert.equal(readJson(join(out, 'report.json')).ok, true);
            assert.ok(files.includes(`${name}.partial`));
          }
          return;
        }
        assert.equal(child.status, 7, child.stdout + child.stderr);
        const report = JSON.parse(child.stdout);
        assert.equal(report.error.reason, 'io_failed');
        assert.deepEqual(files.filter(file => file.endsWith('.partial')), []);
        assert.deepEqual(readJson(join(out, 'report.json')), report);
        assert.deepEqual(files.sort(),
          [...Object.keys(report.files), 'report.json'].sort());
      });
  }
}

for (const [signal, status] of [['SIGINT', 130], ['SIGTERM', 143],
  ['SIGHUP', 129]]) {
  test(`${signal} stops the builder and leaves no temporary directory`,
    async t => {
      const work = workspace(t);
      const temporary = join(work, 'tmp');
      mkdirSync(temporary);
      const design = join(work, 'design.tsx');
      writeFileSync(design, 'console.log("started"); while (true);');
      const child = spawn(process.execPath, [join(adapterRoot, 'adapter.mjs'),
        'build', '--design', design, '--out', join(work, 'out')],
      { env: { ...process.env, TMPDIR: temporary } });
      let text = '';
      child.stdout.on('data', chunk => { text += chunk; });
      const ended = new Promise(done => child.on('close', done));
      for (let i = 0; i < 100; i += 1) {
        if (readdirSync(temporary).length === 2) break;
        await new Promise(done => setTimeout(done, 50));
      }
      assert.equal(readdirSync(temporary).length, 2, 'the builder started');
      await new Promise(done => setTimeout(done, 500));
      const sent = Date.now();
      child.kill(signal);
      assert.equal(await ended, status);
      assert.ok(Date.now() - sent < 10_000, 'the builder ran to its limit');
      assert.equal(JSON.parse(text).error.reason, 'interrupted');
      assert.deepEqual(readdirSync(work).sort(), ['design.tsx', 'tmp']);
      assert.deepEqual(readdirSync(temporary), []);
    });
}
