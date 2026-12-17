import { deepStrictEqual, equal } from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { synthetic } from './panel.mjs';

const expected = {
  V24: 'J1.1 U1.1 U3.1', V5: 'R1.1 R2.1 TP1.1 U1.3 U2.1',
  GND: 'J1.2 J2.2 TP2.1 U1.2 U2.2 U3.2',
  LIMIT_A: 'J2.1 R1.2 TP3.1 U2.3', LIMIT_B: 'J2.3 R2.2 TP4.1 U2.4',
  STEP: 'U2.5 U3.3', DIR: 'U2.6 U3.4', A1: 'J3.1 U3.5', A2: 'J3.2 U3.6',
  B1: 'J3.3 U3.7', B2: 'J3.4 U3.8',
};
const oracle = Object.entries(expected).flatMap(([net, nodes]) =>
  nodes.split(' ').map(node => `${node} ${net}`)).sort();
const binary = process.argv[2];
function run(input, status) {
  const child = spawnSync(binary, [], { input, encoding: 'utf8', timeout: 5000 });
  if (child.error) throw child.error;
  equal(child.status, status, child.stderr || `unexpected status ${child.status}`);
  if (status !== 0) equal(child.stdout, '');
  return child.stdout.trim().split(/\r?\n/).sort();
}
const rows = synthetic();
const trace = rows.find(row => row.type === 'source_trace');
const port = rows.find(row => row.type === 'source_port');
const input = JSON.stringify(rows);
deepStrictEqual(run(input, 0), oracle);
deepStrictEqual(run(input.padEnd(1048576), 0), oracle);
const changed = rows.map(row => row.source_trace_id === 't_p_TP4_1'
  ? {...row, connected_source_net_ids: ['n_LIMIT_A']} : row);
deepStrictEqual(run(JSON.stringify(changed), 0),
  oracle.map(line => line === 'TP4.1 LIMIT_B' ? 'TP4.1 LIMIT_A' : line).sort());
deepStrictEqual(run(JSON.stringify(rows.toReversed()), 0), oracle);
for (const invalid of ['', '[]', '{', ' '.repeat(1048577),
  JSON.stringify(rows.filter(row => row !== trace)), JSON.stringify(rows.concat(port)),
  JSON.stringify(rows.concat(trace)), input.replace('"pin_number":1', '"pin_number":1.5'),
  input.replace('"connected_source_net_ids":["n_V24"]', '"connected_source_net_ids":["missing"]'),
  JSON.stringify(rows.concat({ type: 'source_trace_not_connected_error' }))]) run(invalid, 2);
console.log(`PASS native importer: ${oracle.length} pins, ${Object.keys(expected).length} nets, reversed input and 10 rejection cases`);
if (process.argv[3]) {
  const xml = await Bun.file(process.argv[3]).text();
  const actual = [];
  for (const [, name, body] of xml.matchAll(/<net\s+[^>]*?\bname="\/?([^"]+)"[^>]*>([\s\S]*?)<\/net>/g)) {
    for (const [, ref, pin] of body.matchAll(/<node\s+ref="([^"]+)"\s+pin="([^"]+)"/g)) {
      actual.push(`${ref}.${pin} ${name}`);
    }
  }
  deepStrictEqual(actual.sort(), oracle);
  const values = new Map(Array.from(xml.matchAll(/<comp ref="([^"]+)">\s*<value>([^<]+)<\/value>/g),
    ([,ref,value]) => [ref,value]));
  equal(values.get('R1'), '10k');
  equal(values.get('R2'), process.argv[4] ?? '10k');
  console.log('PASS KiCad exported pin groups and resistor values');
}
