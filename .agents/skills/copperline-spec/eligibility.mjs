// Scheduling only. Never close issues, edit dependencies, publish commits or approve a merge.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { equal, ok } from 'node:assert/strict';

const repo = 'Gopalzz-work/copperline';
const project = `https://api.github.com/repos/${repo}`;
const sha = value => typeof value === 'string' && /^[0-9a-f]{40}$/.test(value);

function verifiedPush(run, progress) {
  return run.id === progress.run && run.event === 'push' && run.path === '.github/workflows/verify.yml'
    && run.head_repository?.full_name === repo && run.head_branch === progress.branch
    && run.head_sha === progress.verifiedHead && run.status === 'completed' && run.conclusion === 'success'
    && Number.isSafeInteger(run.check_suite_id) && run.check_suite_id > 0;
}

function green({ run, checks }, progress) {
  if (!verifiedPush(run, progress)) return false;
  const required = checks.filter(check => check.check_suite?.id === run.check_suite_id
    && check.name === 'Copperline required checks');
  const [check] = required;
  return required.length === 1 && check.app?.id === 15368 && check.head_sha === run.head_sha
    && check.status === 'completed' && check.conclusion === 'success';
}

function currentIntegration({ branch, tip, progress }) {
  return progress?.spec === 1 && branch.startsWith('integration/') && progress.branch === branch
    && sha(tip) && progress.verifiedHead === tip && sha(progress.base)
    && Number.isSafeInteger(progress.run) && progress.run > 0;
}

function verifiedSibling(issue, child, { progress, ancestor, ticketTrailer, tip }) {
  if (issue.repository_url !== project || child?.repository_url !== project || child.state !== 'open'
      || !issue.updated_at || child.updated_at !== issue.updated_at) return false;
  const record = progress.records?.[issue.number];
  if (record?.updated !== issue.updated_at || record.state !== 'VERIFIED'
      || record.review !== 'NO FINDINGS' || record.functional !== 'PASS'
      || typeof record.evidence !== 'string' || !record.evidence.trim()) return false;
  return sha(record.sha) && record.sha !== progress.base && ancestor(progress.base, record.sha)
    && ancestor(record.sha, tip) && ticketTrailer(record.sha) === `Copperline-Ticket: #${issue.number}`;
}

export function eligible(number, context, mode = 'dispatch') {
  const own = context.progress?.records?.[number];
  if (mode === 'refresh') {
    ok(['IMPLEMENTING', 'REVIEWED', 'INTEGRATED', 'VERIFIED'].includes(own?.state),
      'Refresh requires an active ticket');
  } else {
    equal(mode, 'dispatch', 'Unknown eligibility mode');
    ok(!own || own.state === 'READY', 'Already dispatched or needs reconciliation');
  }
  const blockedBy = pendingBlockers(number, context);
  if (mode === 'refresh') return { eligible: false, dependenciesMet: !blockedBy.length, blockedBy };
  return { eligible: !blockedBy.length, blockedBy };
}

function pendingBlockers(number, context) {
  const { tip, progress, viewer, tickets, blockers, evidence } = context;
  const children = new Map(tickets.map(issue => [issue.number, issue]));
  equal(children.size, tickets.length, 'Duplicate sub-issue');
  const target = children.get(number);
  ok(target?.repository_url === project && target.state === 'open', 'Expected an open child of #1');
  ok(target.labels.some(label => label.name === 'ready-for-agent'), 'Not ready for an agent');
  ok(target.assignees.every(user => user.login === viewer), 'Conflicting assignee');
  ok(blockers.every(issue => ['open', 'closed'].includes(issue.state) && Number.isSafeInteger(issue.number)),
    'Unknown blocker status');
  const links = new Set(blockers.map(issue => `${issue.repository_url}#${issue.number}`));
  equal(links.size, blockers.length, 'Duplicate dependency');
  const open = blockers.filter(issue => issue.state === 'open');
  equal(open.length, target.issue_dependencies_summary.blocked_by, 'Incomplete dependency graph');
  if (!open.length) return [];

  const pending = open.map(issue => issue.number);
  if (!currentIntegration(context)) return pending;
  const unresolved = open.filter(issue => !verifiedSibling(issue, children.get(issue.number), context));
  if (unresolved.length === open.length || !green(evidence(progress.run, tip), progress)) return pending;
  return unresolved.map(issue => issue.number);
}

function command(tool, ...args) {
  return execFileSync(tool, args, { encoding: 'utf8', timeout: 30000, maxBuffer: 8 * 1024 * 1024 }).trim();
}

function select(number, mode) {
  equal(command('gh', 'repo', 'view', '--json', 'nameWithOwner', '--jq', '.nameWithOwner'), repo);
  equal(command('git', 'rev-parse', '--show-prefix'), '', 'Run at the repository root');
  equal(command('git', 'ls-files', '--', '.copperline-progress.json'), '', 'Refuse a tracked progress record');
  const branch = command('git', 'branch', '--show-current');
  const tip = command('git', 'rev-parse', 'HEAD');
  const api = (path, ...args) => JSON.parse(command('gh', 'api', `repos/${repo}/${path}`, ...args));
  const pages = path => api(path, '--paginate', '--slurp').flat();
  const parent = api('issues/1');
  equal(parent.state, 'open', 'Phase 1 is not open');
  const tickets = pages('issues/1/sub_issues?per_page=100');
  equal(tickets.length, parent.sub_issues_summary.total, 'Incomplete Phase 1 graph');
  let progress = null;
  try {
    progress = JSON.parse(readFileSync('.copperline-progress.json', 'utf8'));
    ok(progress?.spec === 1 && progress.branch === branch && sha(progress.base) && progress.records,
      'Wrong progress record. Reconcile the branch and base first.');
  } catch (error) {
    if (error.code !== 'ENOENT') throw error;
  }
  const decision = eligible(number, { branch, tip, progress, tickets,
    viewer: command('gh', 'api', 'user', '--jq', '.login'),
    blockers: pages(`issues/${number}/dependencies/blocked_by?per_page=100`),
    ancestor: (a, b) => command('git', 'merge-base', a, b) === a,
    ticketTrailer: sha => command('git', 'log', '-1', '--format=%(trailers:key=Copperline-Ticket)', sha),
    evidence: (run, head) => ({ run: api(`actions/runs/${run}`),
      checks: pages(`commits/${head}/check-runs?per_page=100`).map(page => page.check_runs).flat() }),
  }, mode);
  equal(command('git', 'branch', '--show-current'), branch, 'Integration branch changed. Retry.');
  equal(command('git', 'rev-parse', 'HEAD'), tip, 'Integration tip changed. Retry.');
  return { number, branch, tip, ...decision };
}

if (import.meta.main) {
  const args = process.argv.slice(2);
  const refresh = args[0] === '--refresh';
  const number = Number(args.at(-1));
  ok(args.length === (refresh ? 2 : 1) && Number.isSafeInteger(number) && number > 1,
    'Usage: eligibility.mjs [--refresh] TICKET_NUMBER');
  const result = select(number, refresh ? 'refresh' : 'dispatch');
  process.stdout.write(`${JSON.stringify(result)}\n`);
  if (!(refresh ? result.dependenciesMet : result.eligible)) process.exitCode = 1;
}
