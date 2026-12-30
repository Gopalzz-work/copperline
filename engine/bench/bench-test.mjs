// The rules of the benchmark: a failure is never a good sample, and a missing
// sample stops the run. Run it with Bun or Node.
import { deepStrictEqual, equal, throws } from 'node:assert/strict';
import { comparison, hits, judge, judgePairs, pairOrder, problems, refusesKicad, regressions, samples, slowPairs, stats, targets } from './bench.mjs';

const good = (count, ms) => Array.from({ length: count }, () => ({ ms, outcome: 'ok' }));

// Quantiles are samples, and the target includes its limit.
const ramp = Array.from({ length: 100 }, (_, i) => ({ ms: 100 - i, outcome: 'ok' }));
deepStrictEqual(stats(ramp, 100, 95), { samples: 100, p50_ms: 50, p95_ms: 95, max_ms: 100, failures: 0, timeouts: 0, target_ms: 95, met: true });
equal(stats(ramp, 100, 94).met, false);
throws(() => stats(good(99, 1), 100), /sample count/);
throws(() => stats([...good(99, 1), { ms: 0, outcome: 'ok' }], 100), /no time/);
throws(() => stats([...good(99, 1), { ms: null, outcome: 'ok' }], 100), /no time/);

// One failure stops the target, also when the quantile is good. A sixth of a
// hundred samples as a failure moves the p95 to no value.
for (const outcome of ['timeout', 'crash', 'failed', 'mismatch', 'kicad_started', 'not_run']) {
  const one = stats([...good(99, 1), { ms: null, outcome }], 100, 10);
  deepStrictEqual([one.p95_ms, one.max_ms, one.met], [1, null, false]);
  equal(one.failures + one.timeouts, 1);
  equal(one.timeouts, outcome === 'timeout' ? 1 : 0);
  equal(stats([...good(94, 1), ...Array(6).fill({ ms: null, outcome })], 100, 10).p95_ms, null);
  // A time on a failed sample does not count.
  equal(stats([...good(94, 5), ...Array(6).fill({ ms: 1, outcome })], 100, 10).p95_ms, null);
}

const answer = { status: 0, digest: 'a', work: { kicad_processes: 0 } };
equal(judge(answer, 'a', true), 'ok');
equal(judge(answer, 'b', true), 'mismatch');
equal(judge({ ...answer, status: 4 }, 'a', true), 'failed');
equal(judge({ ...answer, work: { kicad_processes: 1 } }, 'a', true), 'kicad_started');
equal(judge({ ...answer, work: { kicad_processes: 1 } }, 'a', false), 'ok');
equal(judge({ ms: null, outcome: 'timeout' }, 'a', true), 'timeout');

// Each side is first in about half of the pairs.
const first = Array.from({ length: samples.pairs }, (_, i) => pairOrder(i)[0]).filter(side => side === 'first').length;
equal(first, 16);
deepStrictEqual([...pairOrder(0)].sort(), [...pairOrder(1)].sort());

deepStrictEqual(hits([{ work: { files_reused: 3, files_parsed: 1, installations_reused: 1, installations_checked: 0, kicad_processes: 0 } }, {}]),
  { files_reused: 3, files_parsed: 1, installations_reused: 1, installations_checked: 0, file_hit_rate: 0.75, kicad_processes: 0 });
equal(hits([]).file_hit_rate, null);

const side = { ms: 2, outcome: 'ok', kib: 4, digest: 'd' };
deepStrictEqual(comparison(Array(31).fill({ full: side, warm: { ...side, ms: 1 } }), 2).pairs[0],
  { baseline: { us: 2000, kib: 4, digest: 'd' }, candidate: { us: 1000, kib: 4, digest: 'd' } });
throws(() => comparison(Array(30).fill({ full: side, warm: side }), 2));
throws(() => comparison(Array(31).fill({ full: side, warm: { ...side, outcome: 'timeout' } }), 2), /no measurement/);

// A missed target counts for the pinned project only. A failure counts for all.
const slow = { met: false, p95_ms: 2, target_ms: 1, failures: 0, timeouts: 0 };
equal(problems({ panel: { lookup: slow } }, true).length, 1);
equal(problems({ panel: { lookup: slow } }, false).length, 0);
equal(problems({ tenfold: { lookup: slow } }, true).length, 0);
equal(problems({ panel: { first_use: { outcome: 'mismatch' } } }, false).length, 1);
equal(problems({ panel: { first_use: { outcome: 'ok' } } }, false).length, 0);
equal(problems({ tenfold: { tool: { lookup: { failures: 1, timeouts: 0 } } } }, false).length, 1);
const build = { p50_ms: 100, p95_ms: 200, failures: 0, timeouts: 0 };
deepStrictEqual(regressions({ baseline: build, candidate: { ...build, p50_ms: 175, p95_ms: 300 } }), []);
equal(regressions({ baseline: build, candidate: { ...build, p50_ms: 176 } }).length, 1);
equal(regressions({ baseline: build, candidate: { ...build, p95_ms: 301 } }).length, 1);
equal(regressions({ baseline: build, candidate: { ...build, failures: 1, p95_ms: null } }).length, 1);

// Only the exact refusal of the installed KiCad makes the earlier build no baseline.
const refusal = (category, reason, more = {}) => ({ outcome: 'failed', status: 7, text: JSON.stringify({ ok: false, error: { category, reason } }), ...more });
equal(refusesKicad(refusal('environment', 'unsupported_version')), true);
for (const other of [
  refusal('environment', 'missing_cli'), refusal('invalid_input', 'unsupported_version'),
  refusal('environment', 'unsupported_version', { status: 2 }), refusal('environment', 'unsupported_version', { status: null }),
  refusal('environment', 'unsupported_version', { outcome: 'timeout' }), refusal('environment', 'unsupported_version', { outcome: undefined }),
  { outcome: 'failed', status: 7, text: '' }, { outcome: 'failed', status: 7, text: 'null' }, { outcome: 'failed', status: 7, text: '{"ok":false}' },
  { outcome: 'failed', status: 7, text: '{"ok":true,"error":{"category":"environment","reason":"unsupported_version"}}' },
]) equal(refusesKicad(other), false);

// A refusal in each pair ends the comparison, and never hides a failure of the
// candidate. A refusal in some pairs only is a failure.
const pairsOf = (baseline, candidate) => Array.from({ length: samples.pairs }, (_, i) => ({ baseline: baseline(i), candidate: candidate(i) }));
const outcomeOf = pairs => {
  const baseline_refused_kicad = judgePairs(pairs);
  return regressions({ baseline_refused_kicad, baseline: stats(pairs.map(pair => pair.baseline), samples.pairs), candidate: stats(pairs.map(pair => pair.candidate), samples.pairs) });
};
const refusedSample = () => ({ ms: null, outcome: 'failed', digest: 'r', refused: true });
const failedSample = () => ({ ms: null, outcome: 'failed', digest: 'r', refused: false });
const goodSample = (digest = 'c') => ({ ms: 100, outcome: 'ok', digest });
equal(judgePairs([]), false);
deepStrictEqual(outcomeOf(pairsOf(refusedSample, () => goodSample())), []);
deepStrictEqual(outcomeOf(pairsOf(() => ({ ...goodSample(), refused: false }), () => goodSample())), []);
for (const at of [0, 15, samples.pairs - 1]) {
  for (const outcome of ['failed', 'timeout']) {
    equal(outcomeOf(pairsOf(refusedSample, i => (i === at ? { ms: null, outcome, digest: 'x' } : goodSample()))).length > 0, true);
  }
  equal(outcomeOf(pairsOf(refusedSample, i => goodSample(i === at ? 'other' : 'c'))).length > 0, true);
  equal(outcomeOf(pairsOf(i => (i === at ? failedSample() : refusedSample()), () => goodSample())).length > 0, true);
  equal(outcomeOf(pairsOf(i => (i === at ? { ...goodSample(), refused: false } : refusedSample()), () => goodSample())).length > 0, true);
  equal(outcomeOf(pairsOf(i => (i === at ? refusedSample() : { ...goodSample(), refused: false }), () => goodSample())).length > 0, true);
}
equal(outcomeOf(pairsOf(failedSample, () => goodSample())).length > 0, true);
equal(outcomeOf(pairsOf(() => ({ ...goodSample('b'), refused: false }), () => goodSample())).length > 0, true);
deepStrictEqual(slowPairs({ panel: { pairs: { value: { ratio_p50: 2 }, lookup: { ratio_p50: 1.9 }, block: { ratio_p50: null } } } }),
  ['panel lookup: not 2 times as fast as a full run', 'panel block: not 2 times as fast as a full run']);
deepStrictEqual(targets, { open: 1000, lookup: 10, lookup_gnd: 10, value: 50, block: 200 });
process.stdout.write('PASS benchmark rules\n');
