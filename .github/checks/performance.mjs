// Compare cold importer runs on the same runner. This is not a warm engine SLA.
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { deepStrictEqual, equal, ok } from 'node:assert/strict';
import { panel, synthetic } from '../../prototype/panel.mjs';

const hash = data => createHash('sha256').update(data).digest('hex');
const input = JSON.stringify(synthetic()).padEnd(1048576);
const expected = panel.flatMap(([ref, , nets]) =>
  nets.map((net, pin) => `${ref}.${pin + 1} ${net}`)).sort();
const samples = { baseline: [], candidate: [] };

function sample(build) {
  const start = process.hrtime.bigint();
  const result = spawnSync('/usr/bin/time', ['-f', '%M', '-o', 'peak.txt', `./${build}/importer`],
    { input, encoding: 'utf8', timeout: 5000 });
  const us = Number((process.hrtime.bigint() - start) / 1000n);
  if (result.error) throw result.error;
  equal(result.status, 0, result.stderr);
  deepStrictEqual(result.stdout.trim().split('\n').sort(), expected);
  const kib = Number(readFileSync('peak.txt', 'utf8'));
  ok(Number.isSafeInteger(kib) && kib > 0 && us > 0);
  return { us, kib, digest: hash(result.stdout) };
}

const names = Object.keys(samples);
for (const name of names) sample(name);
for (let pair = 0; pair < 31; ++pair) {
  for (const name of pair % 2 ? names.toReversed() : names) {
    samples[name].push(sample(name));
    equal(samples[name][pair].digest, samples.baseline[0].digest);
  }
}
writeFileSync('evidence/timings.json', JSON.stringify({ input: hash(input), samples }, null, 2));
const times = name => samples[name].map(s => s.us).sort((a,b) => a-b);
const peak = name => Math.max(...samples[name].map(s => s.kib));
// Allow process launch jitter and one MiB of page accounting variation.
for (const index of [15, 29]) {
  ok(times('candidate')[index] <= times('baseline')[index] * 1.25 + 1000, `latency regression at rank ${index+1}`);
}
ok(peak('candidate') <= peak('baseline') + 1024, 'peak memory regression');
