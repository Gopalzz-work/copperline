import { deepStrictEqual, equal, notDeepStrictEqual, throws } from 'node:assert/strict';
import { check, schedule, stats } from './performance.mjs';

const order = schedule('fixture');
deepStrictEqual(order, schedule('fixture'));
notDeepStrictEqual(order, schedule('another run'));
equal(order.length, 240);
const counts = new Map();
for (const group of order) {
  deepStrictEqual(group.toSorted(), ['baseline', 'candidate', 'control']);
  const key = group.join(',');
  counts.set(key, (counts.get(key) ?? 0) + 1);
}
equal(counts.size, 6);
for (const count of counts.values()) equal(count, 40);

const data = (us, kib = 4096) => order.map(() => ({ us, kib, outerUs: us + 100 }));
const baseline = stats(data(10000));
const noisyParent = data(10000);
for (let i = 0; i < noisyParent.length; i += 6) noisyParent[i].outerUs += 20000;
check({ baseline, control: baseline, candidate: stats(noisyParent) });
check({ baseline, control: baseline, candidate: stats(data(13500, 5120)) });
throws(() => check({ baseline, control: stats(data(20000)), candidate: baseline }), /control/);
throws(() => check({ baseline, control: stats(data(5000)), candidate: baseline }), /control/);
throws(() => check({ baseline, control: baseline, candidate: stats(data(13501)) }), /median/);
throws(() => check({ baseline, control: baseline, candidate: stats(data(10000, 5121)) }), /memory/);
const slowTail = data(10000);
for (const row of slowTail.slice(-13)) row.us = 20000;
throws(() => check({ baseline, control: baseline, candidate: stats(slowTail) }), /p95/);
throws(() => stats(slowTail.slice(1)), /sample count/);
process.stdout.write('PASS balanced order, host jitter, control, latency, memory and missing evidence\n');
