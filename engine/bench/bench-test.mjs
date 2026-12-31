// The rules of the benchmark: a failure is never a good sample, and a missing
// sample stops the run. Run it with Bun or Node.
import { deepStrictEqual, equal, throws } from 'node:assert/strict';
import { allProblems, comparePairs, comparison, hits, judge, kicadRefusal, pairOrder, problems, regressions, samples, slowPairs, stats, targets } from './bench.mjs';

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
const refusal = (category, reason, more = {}) => ({ ms: 5, outcome: 'failed', status: 7, text: JSON.stringify({ ok: false, error: { category, reason } }), ...more });
const refused = refusal('environment', 'unsupported_version');
deepStrictEqual(kicadRefusal(refused), { status: 7, category: 'environment', reason: 'unsupported_version' });
const notRefused = [
  refusal('environment', 'missing_cli'), refusal('invalid_input', 'unsupported_version'),
  { ...refused, status: 2 }, { ...refused, status: null }, { ...refused, outcome: 'timeout' }, { ...refused, outcome: undefined },
  { ...refused, text: '' }, { ...refused, text: 'null' }, { ...refused, text: '{"ok":false}' },
  { ...refused, text: '{"ok":true,"error":{"category":"environment","reason":"unsupported_version"}}' },
];
for (const other of notRefused) equal(kicadRefusal(other), null);

// The comparison with false programs. A refusal in each pair ends the comparison, and
// never hides a failure or a wrong answer of the candidate.
const netReport = (more = {}, selection = {}) => JSON.stringify({ ok: true, selection: { kind: 'net', query: 'GND', found: true, ...selection }, ...more });
const goodAnswer = { ms: 100, outcome: undefined, status: 0, text: netReport(), kib: 4 };
const verdict = (baseline, candidate) => {
  const count = { baseline: 0, cli: 0 };
  const { pairs, ...builds } = comparePairs((name, net) => {
    equal(net, 'GND');
    return (name === 'baseline' ? baseline : candidate)(count[name]++);
  });
  deepStrictEqual([count.baseline, count.cli, pairs.length], Array(3).fill(samples.pairs));
  return { builds, pairs, passes: allProblems({ projects: {}, builds }, false).length === 0 };
};
const always = answer => () => answer;
const except = (at, answer, usual) => i => (i === at ? answer : usual);
const first31 = verdict(always(refused), always(goodAnswer));
deepStrictEqual([first31.passes, first31.builds.baseline_refused_kicad, first31.builds.baseline.failures, first31.builds.candidate.p95_ms], [true, true, samples.pairs, 100]);
deepStrictEqual(first31.pairs[0].baseline.refusal, { status: 7, category: 'environment', reason: 'unsupported_version' });
const normal = verdict(always(goodAnswer), always(goodAnswer));
deepStrictEqual([normal.passes, normal.builds.baseline_refused_kicad], [true, false]);
equal(verdict(always(goodAnswer), always({ ...goodAnswer, ms: 176 })).passes, false);
for (const other of notRefused) equal(verdict(always(other), always(goodAnswer)).passes, false);
const badAnswers = [
  { ...goodAnswer, ms: null, outcome: 'failed', status: 1 }, { ...goodAnswer, ms: null, outcome: 'timeout' }, { ...refused, ms: null },
  { ...goodAnswer, text: '' }, { ...goodAnswer, text: 'WRONG' }, { ...goodAnswer, text: netReport({ ok: false }) },
  { ...goodAnswer, text: netReport({}, { found: false }) }, { ...goodAnswer, text: netReport({}, { query: 'VCC' }) },
  { ...goodAnswer, text: netReport({}, { kind: 'part' }) }, { ...goodAnswer, text: netReport({ selection: undefined }) },
];
for (const bad of badAnswers) {
  equal(verdict(always(refused), always(bad)).passes, false);
  equal(verdict(always(goodAnswer), always(bad)).passes, false);
  for (const at of [0, 15, samples.pairs - 1]) equal(verdict(always(refused), except(at, bad, goodAnswer)).passes, false);
}
for (const at of [0, 15, samples.pairs - 1]) {
  equal(verdict(always(refused), except(at, { ...goodAnswer, text: netReport({ more: 1 }) }, goodAnswer)).passes, false);
  equal(verdict(except(at, notRefused[0], refused), always(goodAnswer)).passes, false);
  equal(verdict(except(at, goodAnswer, refused), always(goodAnswer)).passes, false);
  equal(verdict(except(at, refused, goodAnswer), always(goodAnswer)).passes, false);
}
deepStrictEqual(slowPairs({ panel: { pairs: { value: { ratio_p50: 2 }, lookup: { ratio_p50: 1.9 }, block: { ratio_p50: null } } } }),
  ['panel lookup: not 2 times as fast as a full run', 'panel block: not 2 times as fast as a full run']);
deepStrictEqual(targets, { open: 1000, lookup: 10, lookup_gnd: 10, value: 50, block: 200 });
process.stdout.write('PASS benchmark rules\n');
