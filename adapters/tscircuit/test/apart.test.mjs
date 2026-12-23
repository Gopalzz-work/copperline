// Blocks that tscircuit renders apart, and values without a record.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { assertRefused, block, board, build, resistor, wholeBoard }
  from './helpers.mjs';

// tscircuit renders a block with one of these properties apart from the design
// and builds a reduced copy of it. The copy loses states without a message.
const cached = '_subcircuitCachingEnabled';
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
