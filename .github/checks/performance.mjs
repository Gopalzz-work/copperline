// Compare unmodified release binaries. The control reuses the baseline executable.
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { deepStrictEqual, equal, ok } from 'node:assert/strict';
import { panel, synthetic } from '../../.ci-fixture/prototype/panel.mjs';

const hash = data => createHash('sha256').update(data).digest('hex');
const builds = { baseline: './baseline/importer', control: './baseline/importer', candidate: './candidate/importer' };
const groups = 240;

// Each of the six orders occurs equally often. Record the seed and actual order for replay.
export function schedule(seed) {
  const orders = [];
  for (const first of Object.keys(builds)) {
    const rest = Object.keys(builds).filter(name => name !== first);
    orders.push([first, ...rest], [first, ...rest.toReversed()]);
  }
  return Array.from({ length: groups }, (_, i) => ({ key: hash(`${seed}:${i}`), order: orders[i % orders.length] }))
    .sort((a, b) => a.key.localeCompare(b.key)).map(row => row.order);
}

export function stats(rows) {
  equal(rows.length, groups, 'incomplete sample count');
  const times = rows.map(row => row.us).sort((a, b) => a - b);
  const quantile = p => times[Math.ceil(p * times.length) - 1];
  return { median: quantile(0.5), p95: quantile(0.95), peak: Math.max(...rows.map(row => row.kib)) };
}

function compare(label, reference, measured) {
  for (const metric of ['median', 'p95']) {
    const limit = reference[metric] * 1.25 + 1000;
    ok(measured[metric] <= limit, `${label} ${metric}: ${measured[metric]} us exceeds ${limit} us`);
  }
  ok(measured.peak <= reference.peak + 1024, `${label} peak memory exceeds baseline + 1 MiB`);
}

export function check({ baseline, control, candidate }) {
  compare('unstable control', baseline, control);
  compare('unstable control', control, baseline);
  compare('candidate', baseline, candidate);
}

const expected = panel.flatMap(([ref, , nets]) =>
  nets.map((net, pin) => `${ref}.${pin + 1} ${net}`)).sort();

export function sample(name, run = spawnSync, now = process.hrtime.bigint) {
  const start = now();
  const result = run('./native-time', [builds[name]], { encoding: 'utf8', timeout: 7000 });
  const outerUs = Number((now() - start) / 1000n);
  if (result.error) throw result.error;
  equal(result.status, 0, `${name} failed: ${result.stderr}`);
  deepStrictEqual(result.stdout.trim().split('\n').sort(), expected);
  ok(/^\d+ \d+ \d+\n$/.test(result.stderr), 'missing or invalid native timing');
  const [us, cpuUs, kib] = result.stderr.trim().split(' ').map(Number);
  ok([us, cpuUs, kib, outerUs].every(value => Number.isSafeInteger(value) && value > 0));
  return { us, cpuUs, outerUs, kib, digest: hash(result.stdout) };
}

if (import.meta.main) {
  const input = JSON.stringify(synthetic()).padEnd(1048576);
  writeFileSync('fixture.json', input, { flag: 'wx' });
  const seed = process.env.GITHUB_RUN_ID ?? 'development';
  const order = schedule(seed);
  const samples = { baseline: [], control: [], candidate: [] };
  const binaries = Object.fromEntries(Object.entries(builds).map(([name, path]) => [name, hash(readFileSync(path))]));
  const digest = sample('baseline').digest;
  equal(sample('candidate').digest, digest);
  for (const group of order) {
    for (const name of group) {
      const row = sample(name);
      equal(row.digest, digest);
      samples[name].push(row);
    }
  }
  const summary = Object.fromEntries(Object.entries(samples).map(([name, rows]) => [name, stats(rows)]));
  const report = { input: hash(input), binaries, seed, order, samples, summary };
  writeFileSync('evidence/timings.json', JSON.stringify(report, null, 2));
  process.stdout.write(`${JSON.stringify(summary)}\n`);
  check(summary);
}
