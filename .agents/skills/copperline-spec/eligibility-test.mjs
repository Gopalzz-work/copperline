import { deepStrictEqual, throws } from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { eligible } from './eligibility.mjs';

const repo = 'Gopalzz-work/copperline';
const branch = 'integration/phase-1';
const base = '1'.repeat(40), commit = '2'.repeat(40), tip = '3'.repeat(40);
const ticket = number => ({ number, state: 'open', updated_at: '2026-12-17T00:00:00Z',
  repository_url: `https://api.github.com/repos/${repo}`, labels: [{ name: 'ready-for-agent' }], assignees: [],
  issue_dependencies_summary: { blocked_by: 0 } });
const first = ticket(2), next = ticket(3);
next.issue_dependencies_summary.blocked_by = 1;
const verified = item => ({ state: 'VERIFIED', updated: item.updated_at, sha: String(item.number).repeat(40),
  review: 'NO FINDINGS', functional: 'PASS', evidence: `review #${item.number} and test log` });
const record = verified(first);
const progress = { spec: 1, branch, base, records: { 2: record }, verifiedHead: tip, run: 47 };
const run = { id: 47, head_sha: tip, head_branch: branch, event: 'push', status: 'completed',
  conclusion: 'success', head_repository: { full_name: repo }, path: '.github/workflows/verify.yml', check_suite_id: 300 };
const check = { name: 'Copperline required checks', head_sha: tip, status: 'completed',
  conclusion: 'success', app: { id: 15368 }, check_suite: { id: 300 } };
const chain = [base, commit, '4'.repeat(40), '5'.repeat(40), '6'.repeat(40), tip];
const inputs = { branch, tip, progress, viewer: 'coordinator', tickets: [first, next], blockers: [first],
  ancestor: (a,b) => chain.includes(a) && chain.indexOf(a) <= chain.indexOf(b),
  ticketTrailer: sha => `Copperline-Ticket: #${sha[0]}`,
  evidence: () => ({ run, checks: [check] }) };
const select = overrides => eligible(3, { ...inputs, ...overrides }).blockedBy;
const blocked = [2];
deepStrictEqual(eligible(2, { ...inputs, progress: null, blockers: [] }), { eligible: true, blockedBy: [] });
deepStrictEqual(eligible(3, { ...inputs, progress: null }), { eligible: false, blockedBy: [2] });
deepStrictEqual(select({ progress: null }), blocked);
deepStrictEqual(select({}), []);
deepStrictEqual(select({ blockers: [{ ...first, state: 'closed' }], tickets: [first, ticket(3)], progress: null }), []);
for (const state of ['READY','IMPLEMENTING','REVIEWED','INTEGRATED','CLOSED']) {
  deepStrictEqual(select({ progress: { ...progress, records: { 2: { ...record, state } } } }), blocked);
}
for (const patch of [{ updated: 'stale' }, { sha: 'f'.repeat(40) }, { review: 'BLOCKED' }, { functional: 'FAIL' }, { evidence: '' }]) {
  deepStrictEqual(select({ progress: { ...progress, records: { 2: { ...record, ...patch } } } }), blocked);
}
for (const patch of [{ branch: 'integration/other' }, { spec: 7 }, { verifiedHead: commit }, { base: commit }]) {
  deepStrictEqual(select({ progress: { ...progress, ...patch } }), blocked);
}
for (const patch of [{ event: 'pull_request' }, { head_sha: commit }, { conclusion: 'failure' }, { head_branch: 'main' },
  { path: 'other.yml' }, { head_repository: { full_name: 'other/project' } }]) {
  deepStrictEqual(select({ evidence: () => ({ run: { ...run, ...patch }, checks: [check] }) }), blocked);
}
for (const checks of [[], [{ ...check, app: { id: 123 } }], [{ ...check, conclusion: 'skipped' }],
  [{ ...check, check_suite: { id: 301 } }], [check, { ...check, conclusion: 'failure' }]]) {
  deepStrictEqual(select({ evidence: () => ({ run, checks }) }), blocked);
}
deepStrictEqual(select({ blockers: [{ ...first, repository_url: 'another repo' }] }), blocked);
deepStrictEqual(select({ tickets: [next] }), blocked);
// Every subset must report exactly the remaining open, unverified siblings.
const siblings = [2, 4, 5, 6].map(ticket);
const two = { ...next, issue_dependencies_summary: { blocked_by: 2 } };
const duplicate = { tickets: [two, ...siblings], blockers: [first, first] };
throws(() => select(duplicate), /Duplicate dependency/);
deepStrictEqual(select({ tickets: [two, ...siblings], blockers: [first, ticket(4)],
  progress: { ...progress, records: { 2: record, 4: record } } }), [4]);
// Keep Git's trailer keys: an empty duplicate must not become invisible after trim().
for (const values of [[], ['#2'], ['#4'], ['#2','#4'], ['#2',''], ['','#2'], ['#2','#2']]) {
  const lines = values.map(value => `Copperline-Ticket: ${value}\n`).join('');
  const input = `Ticket change\n\n${lines}`;
  const trailer = execFileSync('git', ['interpret-trailers', '--parse'], { input, encoding: 'utf8' }).trim();
  const expected = values.length === 1 && values[0] === '#2' ? [] : blocked;
  deepStrictEqual(select({ ticketTrailer: () => trailer }), expected);
}
const manual = { ...check, check_suite: { id: 301 } };
deepStrictEqual(select({ evidence: () => ({ run, checks: [manual, check] }) }), []);
deepStrictEqual(select({ evidence: () => ({ run, checks: [manual, { ...check, conclusion: 'failure' }] }) }), blocked);
for (let mask = 0; mask < 16; ++mask) {
  const missing = siblings.filter((_, i) => !(mask & (1 << i)));
  const records = Object.fromEntries(siblings.filter(item => !missing.includes(item)).map(item => [item.number, verified(item)]));
  const target = { ...next, issue_dependencies_summary: { blocked_by: siblings.length } };
  deepStrictEqual(select({ tickets: [target, ...siblings], blockers: siblings, progress: { ...progress, records } }),
    missing.map(item => item.number));
}
throws(() => select({ blockers: [] }));
throws(() => select({ blockers: [{ ...first, state: 'unknown' }] }));
throws(() => select({ tickets: [first, { ...next, assignees: [{ login: 'other' }] }] }));
throws(() => select({ tickets: [first, { ...next, labels: [] }] }));
// Recheck dependencies without releasing a second worker or changing the record.
for (const state of ['IMPLEMENTING', 'REVIEWED', 'INTEGRATED', 'VERIFIED']) {
  const active = { ...progress, records: { ...progress.records, 3: { state } } };
  const original = JSON.stringify(active);
  const refresh = overrides => eligible(3, { ...inputs, progress: active, ...overrides }, 'refresh');
  throws(() => select({ progress: active }), /Already dispatched/);
  deepStrictEqual(refresh({}), { eligible: false, dependenciesMet: true, blockedBy: [] });
  const paused = { eligible: false, dependenciesMet: false, blockedBy: [2] };
  deepStrictEqual(refresh({ blockers: [{ ...first, updated_at: 'changed' }] }), paused);
  deepStrictEqual(refresh({ tip: '9'.repeat(40) }), paused);
  deepStrictEqual(refresh({ evidence: () => ({ run, checks: [] }) }), paused);
  throws(() => refresh({ blockers: [] }), /Incomplete dependency graph/);
  throws(() => refresh({ tickets: [first, { ...next, labels: [] }] }), /Not ready/);
  throws(() => refresh({ evidence: () => { throw Error('GitHub offline'); } }), /offline/);
  deepStrictEqual(JSON.stringify(active), original);
}
for (const state of ['READY', 'CLOSED', 'other']) {
  const inactive = { ...progress, records: { 3: { state } } };
  throws(() => eligible(3, { ...inputs, progress: inactive }, 'refresh'), /active ticket/);
}
throws(() => eligible(3, inputs, 'refresh'), /active ticket/);
throws(() => eligible(3, inputs, 'invalid'), /mode/);
throws(() => select({ evidence: () => { throw Error('GitHub offline'); } }));
process.stdout.write('PASS: ticket dispatch, active refresh, open dependencies, review, ancestry and hosted evidence\n');
