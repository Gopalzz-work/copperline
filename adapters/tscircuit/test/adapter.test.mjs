// Real tscircuit builds in the sandbox, checked by the installed copperline.
import assert from 'node:assert/strict';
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
  ['a component that throws',
    'const Oops = () => { throw new Error("intentional"); };\n' +
      board('<Oops />'), 5, 'builder_failed'],
  ['a syntax error', 'export default () => (<board', 2, 'invalid_design'],
  ['a missing default export', 'export const x = 1;', 2, 'invalid_design'],
  ['an import outside the subset',
    `import fs from 'node:fs';\n${board('')}\nfs.existsSync('/');`, 5,
    'builder_failed'],
  ['an exit with status 0 and no output',
    `process.exit(0);\n${board('')}`, 5, 'builder_failed'],
]) {
  test(`refuse ${name}`, t => {
    assertRefused(build(t, source), status, reason);
  });
}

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
});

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
