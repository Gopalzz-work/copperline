// The tables of decisions name each record type and each kind of component of
// the pinned packages. The packages are only read as text. A new version with
// another type or kind fails here, so that a person decides about it.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import test from 'node:test';
import { RECORDS, decide } from '../lib/decisions.mjs';
import { normalize } from '../lib/normalize.mjs';
import { adapterRoot, readJson } from './helpers.mjs';

function find(name, ...patterns) {
  const directory = join(adapterRoot, 'node_modules', name, 'dist');
  const found = new Set();
  for (const file of readdirSync(directory, { recursive: true })) {
    if (!/\.m?js$/.test(file)) continue;
    const text = readFileSync(join(directory, file), 'utf8');
    for (const pattern of patterns) {
      for (const [, item] of text.matchAll(pattern)) found.add(item);
    }
  }
  return found;
}

const kinds = readJson(join(adapterRoot, 'builder', 'kinds.json'));
const records = readJson(join(adapterRoot, 'lib', 'records.json'));
const PREFIX = 'source|pcb|schematic|cad|simulation|drawing|system_block';

test('each record type of the pinned packages has one decision', () => {
  const declared = find('circuit-json', /\btype: \w+\.literal\("(\w+)"\)/g);
  assert.ok(declared.size > 200);
  const written = ['@tscircuit/core', '@tscircuit/checks'].map(name =>
    find(name, new RegExp(`\\.((?:${PREFIX})_\\w+)\\.insert\\(`, 'g'),
      new RegExp(`\\btype: "((?:${PREFIX})_\\w+)"`, 'g')));
  assert.ok(written[0].size > 100);
  const types = records.flatMap(group => group.types);
  assert.equal(new Set(types).size, types.length);
  assert.deepEqual([...types].sort(),
    [...new Set([declared, ...written].flatMap(set => [...set]))].sort());
});

test('each kind of component of the pinned core has one decision', () => {
  const found = find('@tscircuit/core', /\bcomponentName: "(\w+)"/g);
  assert.ok(found.size > 100);
  const names = kinds.flatMap(group => group.kinds);
  assert.equal(new Set(names).size, names.length);
  assert.deepEqual([...names].sort(), [...found].sort());
});

test('each decision has a reason, and each layout entry an attempt', () => {
  for (const group of [...records, ...kinds]) {
    assert.ok(['exported', 'layout', 'warning', 'refused']
      .includes(group.decision));
    assert.ok(group.reason.length > 0);
    if (group.decision === 'layout') assert.ok(group.tried.length > 0);
    if (group.decision === 'warning') assert.ok('raise' in group);
  }
});

const root = { type: 'source_group', source_group_id: 'g', name: 'root' };
test('the normalizer follows the table for each type', () => {
  for (const [type, { decision }] of [...RECORDS, ['pcb_new_thing', {}],
    ['schematic_new_thing', {}], ['source_new_thing', {}]]) {
    if (decision === 'exported') {
      assert.equal(decide(type), 'exported');
      continue;
    }
    const run = () => normalize([root, { type }]);
    if (decision === 'layout' || decision === 'warning') {
      assert.deepEqual(run().report.rules
        .filter(({ rule }) => rule.startsWith('drop_record:')),
      [{ rule: `drop_record:${type}`, count: 1 }]);
    } else {
      assert.throws(run, ({ reason }) => reason === (type.includes('error')
        ? 'builder_error' : 'unsupported_construct'), type);
    }
  }
});
