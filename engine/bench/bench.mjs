// Measure the cold opening, the warm lookup and the previews (ticket #26).
// Each answer is compared with the answer of a full recomputation. A timeout, a
// crash, another answer or an unexpected KiCad start is a failure, and a failure
// is never a fast sample. --enforce also needs the target times. Run it with Bun on Linux:
//   bun --no-install engine/bench/bench.mjs --build <release-build> --output <new-directory>
//     [--baseline <copperline>] [--projects panel,stress,tenfold] [--enforce]
import { createHash } from 'node:crypto';
import { spawn } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { cpus, release, tmpdir, totalmem } from 'node:os';
import { join, resolve } from 'node:path';
import { equal, ok } from 'node:assert/strict';

export const targets = { open: 1000, lookup: 10, lookup_gnd: 10, value: 50, block: 200 };
export const samples = { cold: 31, warm: 100, pairs: 31, edited: 31 };
const limits = { cold: 10000, warm: 5000 };
const sheet = 'inputs.kicad_sch';
const nets = ['N5', 'S1_P3', 'X1', '+3V3', 'F7', 'P2'];
const hash = data => createHash('sha256').update(data).digest('hex');
const now = () => Number(process.hrtime.bigint()) / 1e6;
const round = value => (value === null ? null : Math.round(value * 1000) / 1000);
const ratio = (slow, fast) => (slow === null || fast === null ? null : round(slow / fast));

// A failed sample has no time. It counts as slower than each good sample.
export function stats(rows, expected, target = null) {
  equal(rows.length, expected, 'incomplete sample count');
  const times = rows.map(row => (row.outcome === 'ok' ? row.ms : Infinity)).sort((a, b) => a - b);
  ok(times.every(value => value > 0), 'a sample has no time');
  const quantile = p => times[Math.ceil(p * times.length) - 1];
  const finite = value => (value === Infinity ? null : round(value));
  const count = outcome => rows.filter(row => row.outcome === outcome).length;
  const timeouts = count('timeout');
  const failures = rows.length - count('ok') - timeouts;
  const rss = rows.map(row => row.kib ?? 0).reduce((a, b) => Math.max(a, b), 0);
  return {
    samples: rows.length, p50_ms: finite(quantile(0.5)), p95_ms: finite(quantile(0.95)), max_ms: finite(times.at(-1)),
    ...(rss > 0 ? { peak_rss_kib: rss } : {}), failures, timeouts,
    ...(target === null ? {} : { target_ms: target, met: failures + timeouts === 0 && quantile(0.95) <= target }),
  };
}

// Files and installations that a warm request took from the session.
export function hits(rows) {
  const sum = key => rows.reduce((total, row) => total + (row.work?.[key] ?? 0), 0);
  const rate = (used, all) => (all === 0 ? null : round(used / all));
  return {
    files_reused: sum('files_reused'), files_parsed: sum('files_parsed'),
    installations_reused: sum('installations_reused'), installations_checked: sum('installations_checked'),
    file_hit_rate: rate(sum('files_reused'), sum('files_reused') + sum('files_parsed')),
    kicad_processes: sum('kicad_processes'),
  };
}

// The faster order changes with each pair, so a slow drift of the runner counts for both sides.
export const pairOrder = index => (index % 2 === 0 ? ['first', 'second'] : ['second', 'first']);

export function judge(answer, expected, warm) {
  if (answer.outcome !== undefined) return answer.outcome;
  if (answer.status !== 0) return 'failed';
  if (answer.digest !== expected) return 'mismatch';
  return warm && answer.work.kicad_processes !== 0 ? 'kicad_started' : 'ok';
}

class Server {
  constructor(cli, root) {
    this.process = spawn(cli, ['mcp', '--root', root, '--report-limit-bytes', '262144'], { stdio: ['pipe', 'pipe', 'inherit'] });
    this.buffer = '';
    this.id = 0;
    this.process.stdout.setEncoding('utf8');
    this.process.stdout.on('data', data => {
      this.buffer += data;
      const end = this.buffer.indexOf('\n');
      if (end >= 0 && this.wait) this.settle(this.buffer.slice(0, end), end);
    });
    this.process.on('exit', () => this.wait && this.settle(null, -1));
  }

  settle(line, end) {
    const wait = this.wait;
    this.wait = undefined;
    this.buffer = this.buffer.slice(end + 1);
    wait(line);
  }

  // The time is from the write of the request to the complete answer.
  async send(method, params, timeout) {
    const text = `${JSON.stringify({ jsonrpc: '2.0', id: ++this.id, method, params })}\n`;
    const start = now();
    let timer;
    const line = await new Promise(done => {
      this.wait = done;
      timer = setTimeout(() => { this.wait = undefined; done(undefined); }, timeout);
      this.process.stdin.write(text);
    });
    const ms = now() - start;
    clearTimeout(timer);
    if (line === undefined) this.process.kill('SIGKILL');
    return { ms, line };
  }

  async start() {
    const params = { protocolVersion: '2025-11-25', capabilities: {}, clientInfo: { name: 'bench', version: '1' } };
    ok((await this.send('initialize', params, limits.cold)).line, 'the server did not start');
    this.process.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', method: 'notifications/initialized' })}\n`);
    return this;
  }

  async call(tool, argument, timeout = limits.warm) {
    if (this.process.exitCode !== null || this.process.killed) return { ms: null, outcome: 'not_run' };
    const { ms, line } = await this.send('tools/call', { name: tool, arguments: argument }, timeout);
    if (line === undefined) return { ms: null, outcome: 'timeout' };
    if (line === null) return { ms: null, outcome: 'crash' };
    const result = JSON.parse(line).result?.structuredContent;
    if (!result?.report) return { ms: null, outcome: 'failed' };
    return { ms, status: result.exit_status, digest: hash(JSON.stringify(result.report)), work: result.session, report: result.report };
  }

  peak() {
    return Number(/VmHWM:\s+(\d+) kB/.exec(readFileSync(`/proc/${this.process.pid}/status`, 'utf8'))[1]);
  }

  stop() {
    this.process.stdin.end();
  }
}

// A process of Bun counts the memory of Bun, so a small program starts the command
// and reads its peak memory.
function run(context, command, timeout) {
  const start = now();
  const result = Bun.spawnSync([context.tool, 'run', ...command], { timeout, stdout: 'pipe', stderr: 'pipe' });
  const ms = now() - start;
  const outcome = result.exitedDueToTimeout ? 'timeout' : result.success ? undefined : 'failed';
  const kib = Number(/^peak_rss_kib (\d+)$/m.exec(result.stderr.toString())?.[1] ?? 0);
  return { ms: outcome === undefined ? ms : null, outcome, status: result.exitCode, text: result.stdout.toString(), kib };
}

const requests = {
  lookup: i => ['lookup_net', { name: nets[i % nets.length] }],
  lookup_gnd: () => ['lookup_net', { name: 'GND' }],
  value: i => ['preview_value', { sheet, reference: 'R101', value: ['47k', '33k', '1.5k'][i % 3] }],
  block: i => ['preview_block', { sheet, reference: ['R101', 'R103'][i % 2] }],
};

const record = (answer, expected, warm) => {
  const outcome = judge(answer, expected, warm);
  return { ms: outcome === 'ok' ? round(answer.ms) : null, outcome, ...(answer.work ? { work: answer.work } : {}), ...(answer.kib ? { kib: answer.kib } : {}) };
};

// One project: the cold opening, the warm requests, the requests after an edit
// of a file, the pairs and the time in the process.
async function measure(context, project, size) {
  const root = join(project, '..');
  const input = name => ({ project: size, ...name });
  const raw = {};
  const summary = {};
  const reference = await new Server(context.cli, root).start();
  const known = new Map();
  const full = async ([tool, argument]) => {
    const key = JSON.stringify([tool, argument]);
    if (!known.has(key)) {
      const answer = await reference.call(tool, input({ ...argument, full: true }), limits.cold);
      equal(answer.status, 0, `${size}: ${key} failed`);
      ok(answer.work.kicad_processes > 0 && answer.work.files_reused === 0, 'the full run used an earlier result');
      known.set(key, answer);
    }
    return known.get(key);
  };
  const toolchain = (await full(requests.lookup_gnd())).report.toolchain;

  equal((await full(requests.block(0))).report.block.symbols, 25, 'the block has another size');

  raw.open = [];
  const [, { name }] = requests.lookup(0);
  const expected = hash(run(context, [context.cli, 'lookup', project, '--net', name], limits.cold).text);
  equal(expected, hash(`${JSON.stringify((await full(requests.lookup(0))).report)}\n`), 'the command and the server differ');
  for (let i = 0; i < samples.cold; ++i) {
    const answer = run(context, [context.cli, 'lookup', project, '--net', name], limits.cold);
    raw.open.push(record({ ...answer, digest: hash(answer.text) }, expected, false));
  }
  summary.open = stats(raw.open, samples.cold, targets.open);

  const warm = await new Server(context.cli, root).start();
  const first = await warm.call(...withProject(requests.lookup_gnd(), size), limits.cold);
  summary.first_use = record(first, (await full(requests.lookup_gnd())).digest, false);
  for (const kind of Object.keys(requests)) {
    raw[kind] = [];
    // The full answers come first, so they do not use the processor caches
    // between the samples.
    const list = Array.from({ length: samples.warm }, (_, i) => requests[kind](i));
    const wanted = [];
    for (const request of list) wanted.push((await full(request)).digest);
    for (const [i, request] of list.entries()) {
      raw[kind].push(record(await warm.call(...withProject(request, size)), wanted[i], true));
    }
    summary[kind] = { ...stats(raw[kind], samples.warm, targets[kind]), cache: hits(raw[kind]) };
  }

  raw.pairs = {};
  summary.pairs = {};
  for (const kind of size === 'tenfold' ? ['value'] : ['lookup', 'value', 'block']) {
    raw.pairs[kind] = [];
    for (let i = 0; i < samples.pairs; ++i) {
      const [tool, argument] = requests[kind](i);
      const wanted = (await full([tool, argument])).digest;
      const pair = {};
      for (const side of pairOrder(i)) {
        const server = side === 'first' ? reference : warm;
        const answer = await server.call(tool, input(side === 'first' ? { ...argument, full: true } : argument), limits.cold);
        pair[side === 'first' ? 'full' : 'warm'] = { ...record(answer, wanted, side === 'second'), digest: answer.digest, kib: server.peak() };
      }
      raw.pairs[kind].push(pair);
    }
    const [slow, fast] = ['full', 'warm'].map(side => stats(raw.pairs[kind].map(pair => pair[side]), samples.pairs));
    summary.pairs[kind] = { full: slow, warm: fast, ratio_p50: ratio(slow.p50_ms, fast.p50_ms), ratio_p95: ratio(slow.p95_ms, fast.p95_ms) };
  }

  // Another process changes one sheet before each request.
  raw.after_edit = [];
  const path = join(project, sheet);
  const source = readFileSync(path, 'utf8');
  for (let i = 0; i < samples.edited; ++i) {
    const edited = source.replace('"Value" "100n"', `"Value" "${i + 1}n"`);
    ok(edited !== source, 'the edit changes nothing');
    writeFileSync(path, edited);
    const answer = await warm.call('lookup_net', input({ name: 'GND' }));
    const check = await reference.call('lookup_net', input({ name: 'GND', full: true }), limits.cold);
    raw.after_edit.push(record(answer, check.digest, true));
  }
  writeFileSync(path, source);
  ok(raw.after_edit.every(row => row.outcome !== 'ok' || row.work.files_parsed === 1), 'a request did not read the edited sheet');
  summary.after_edit = { ...stats(raw.after_edit, samples.edited), cache: hits(raw.after_edit) };
  summary.server_peak_rss_kib = warm.peak();
  warm.stop();
  reference.stop();

  raw.tool = {};
  summary.tool = {};
  const inner = { lookup: ['lookup', nets[0]], lookup_gnd: ['lookup', 'GND'], value: ['value', sheet, 'R101', '47k'], block: ['block', sheet, 'R101'] };
  for (const [kind, words] of Object.entries(inner)) {
    const answer = run(context, [context.tool, project, String(samples.warm), 'warm', ...words], 60000);
    const rows = answer.text.trim().split('\n').map(line => {
      const [us, status, digest, files_parsed, files_reused, installations_checked, installations_reused, kicad_processes] = line.split(' ');
      return { ms: Number(us) / 1000, status: Number(status), digest, work: { files_parsed: +files_parsed, files_reused: +files_reused, installations_checked: +installations_checked, installations_reused: +installations_reused, kicad_processes: +kicad_processes } };
    });
    raw.tool[kind] = rows.slice(1).map(row => record(row, rows[0].digest, true));
    summary.tool[kind] = { ...stats(raw.tool[kind], samples.warm), peak_rss_kib: answer.kib };
  }
  return { toolchain, raw, summary };
}

const withProject = ([tool, argument], size) => [tool, { project: size, ...argument }];

const parsed = text => {
  try {
    return JSON.parse(text);
  } catch {
    return null;
  }
};

// An earlier build can refuse the installed KiCad, because it does not know this
// version. Then it is no baseline. Only this exact refusal counts: each other
// failure of the earlier build stays a failure. The result is the refusal or null.
export function kicadRefusal({ outcome, status, text }) {
  const report = parsed(text);
  if (outcome !== 'failed' || status !== 7 || report?.ok !== false) return null;
  const { category, reason } = report.error ?? {};
  return category === 'environment' && reason === 'unsupported_version' ? { status, category, reason } : null;
}

// Without a baseline, the answer itself must say that it found the net.
export function findsNet(text, name) {
  const report = parsed(text);
  return report?.ok === true && report.selection?.kind === 'net' && report.selection.query === name && report.selection.found === true;
}

// The output of the two builds must be equal. If the earlier build refused KiCad in
// each pair, the candidate must find the net, with the same output in each pair.
export function comparePairs(ask) {
  const net = 'GND';
  const pairs = [];
  for (let i = 0; i < samples.pairs; ++i) {
    const answers = {};
    for (const side of pairOrder(i)) answers[side] = ask(side === 'first' ? 'baseline' : 'cli', net);
    const sample = answer => ({ ms: round(answer.ms), outcome: answer.outcome ?? 'ok', digest: hash(answer.text), kib: answer.kib });
    pairs.push({
      baseline: { ...sample(answers.first), refusal: kicadRefusal(answers.first) },
      candidate: { ...sample(answers.second), found: findsNet(answers.second.text, net) },
    });
  }
  const baseline_refused_kicad = pairs.every(pair => pair.baseline.refusal !== null);
  for (const { baseline, candidate } of pairs) {
    const equalOutput = candidate.digest === (baseline_refused_kicad ? pairs[0].candidate : baseline).digest;
    if (candidate.outcome === 'ok' && !(equalOutput && (candidate.found || !baseline_refused_kicad))) candidate.outcome = 'mismatch';
  }
  return { pairs, baseline_refused_kicad, baseline: stats(pairs.map(pair => pair.baseline), samples.pairs), candidate: stats(pairs.map(pair => pair.candidate), samples.pairs) };
}

// The same command of the build before the change.
const compareBuilds = (context, project) => comparePairs((name, net) => run(context, [context[name], 'inspect', project, '--net', net], limits.cold));

// Input for c-cpp compare: the baseline is the full recomputation.
export function comparison(pairs, minSpeedup) {
  equal(pairs.length, 31);
  const side = row => {
    equal(row.outcome, 'ok', 'a failed sample is no measurement');
    return { us: Math.max(1, Math.round(row.ms * 1000)), kib: row.kib, digest: row.digest };
  };
  return { minSpeedup, maxKiB: 1048576, pairs: pairs.map(pair => ({ baseline: side(pair.full), candidate: side(pair.warm) })) };
}

// A failure of any sample stops the run on each machine. The targets are absolute
// times for the pinned project, so only --enforce makes a missed one a failure.
export function problems(projects, enforce) {
  const found = [];
  const visit = (value, path) => {
    if (value === null || typeof value !== 'object') return;
    if (value.outcome !== undefined && value.outcome !== 'ok') found.push(`${path}: ${value.outcome}`);
    if (value.failures > 0 || value.timeouts > 0) found.push(`${path}: ${value.failures} failures, ${value.timeouts} timeouts`);
    if (enforce && value.met === false && path.startsWith('/panel/')) found.push(`${path}: p95 ${value.p95_ms} ms, target ${value.target_ms} ms`);
    for (const [key, item] of Object.entries(value)) visit(item, `${path}/${key}`);
  };
  visit(projects, '');
  return found;
}

// The build before the change ran on the same machine at the same time. Most of the
// time is the start of KiCad, so a small part of it is noise.
export function regressions({ baseline, candidate, baseline_refused_kicad = false }) {
  const found = [];
  if (baseline_refused_kicad) {
    if (baseline.failures !== baseline.samples || candidate.failures + candidate.timeouts > 0) found.push('inspect: a sample failed or the outputs differ');
    return found;
  }
  if (baseline.failures + baseline.timeouts + candidate.failures + candidate.timeouts > 0) found.push('inspect: a sample failed or the outputs differ');
  for (const key of ['p50_ms', 'p95_ms']) {
    const limit = baseline[key] * 1.25 + 50;
    if (!(candidate[key] <= limit)) found.push(`inspect ${key}: ${candidate[key]} ms, limit ${round(limit)} ms`);
  }
  return found;
}

// All problems of a report. A problem of the builds counts in each case.
export const allProblems = (report, enforce) => [...problems(report.projects, enforce), ...slowPairs(report.projects), ...(report.builds ? regressions(report.builds) : [])];

// The kept data must save time.
export function slowPairs(projects) {
  return Object.entries(projects).flatMap(([size, { pairs }]) => Object.entries(pairs)
    .filter(([, { ratio_p50 }]) => !(ratio_p50 >= 2)).map(([kind]) => `${size} ${kind}: not 2 times as fast as a full run`));
}

function options(words) {
  const found = { projects: 'panel,stress,tenfold' };
  for (let i = 0; i < words.length; ++i) {
    const name = words[i].slice(2);
    if (name === 'enforce') found.enforce = true;
    else if (['build', 'output', 'baseline', 'projects'].includes(name) && words[i + 1]) found[name] = words[++i];
    else throw new Error(`unknown option ${words[i]}`);
  }
  ok(found.build && found.output, '--build and --output are required');
  return found;
}

function machine(context, build) {
  const entries = JSON.parse(readFileSync(join(build, 'compile_commands.json'), 'utf8'));
  const entry = entries.find(item => item.file.endsWith('engine/src/session.c'));
  const cache = readFileSync(join(build, 'CMakeCache.txt'), 'utf8');
  const compiler = /^CMAKE_C_COMPILER:\w+=(.*)$/m.exec(cache)[1];
  return {
    cpu: cpus()[0].model, cores: cpus().length, memory_bytes: totalmem(), kernel: release(),
    build_type: /^CMAKE_BUILD_TYPE:\w+=(.*)$/m.exec(cache)[1],
    compiler: run(context, [compiler, '--version'], 10000).text.split('\n')[0],
    flags: (entry.command ?? entry.arguments.join(' ')).split(' ').filter(word => /^-(O|std|D|f|m|g|W)/.test(word)).join(' '),
  };
}

if (import.meta.main) {
  const option = options(process.argv.slice(2));
  const build = resolve(option.build);
  const output = resolve(option.output);
  ok(!existsSync(output), 'the output directory exists');
  const context = { cli: join(build, 'copperline'), tool: join(build, 'copperline-session-bench'), baseline: option.baseline && resolve(option.baseline) };
  const work = mkdtempSync(join(tmpdir(), 'copperline-bench-'));
  mkdirSync(output, { recursive: true });
  const report = { schema: 'copperline.benchmark.v1', time: new Date().toISOString(), machine: machine(context, build), binaries: { candidate: hash(readFileSync(context.cli)), ...(context.baseline ? { baseline: hash(readFileSync(context.baseline)) } : {}) }, samples, targets, projects: {} };
  const raw = {};
  try {
    for (const size of option.projects.split(',')) {
      const project = join(work, size);
      mkdirSync(project);
      equal(run(context, [join(build, 'copperline-bench-fixture'), project, size], 60000).status, 0, `project ${size}`);
      const inputs = Object.fromEntries(readdirSync(project).sort().map(name => [name, hash(readFileSync(join(project, name)))]));
      const result = await measure(context, project, size);
      report.toolchain = result.toolchain;
      report.projects[size] = { inputs, ...result.summary };
      raw[size] = result.raw;
      if (context.baseline && size === 'panel') {
        const { pairs, ...summary } = compareBuilds(context, project);
        raw.builds = pairs;
        report.builds = summary;
      }
      for (const [name, value] of Object.entries(inputs)) equal(hash(readFileSync(join(project, name))), value, `${name} changed`);
      if (raw[size].pairs.value.every(pair => pair.full.outcome === 'ok' && pair.warm.outcome === 'ok')) {
        writeFileSync(join(output, `${size}.c-cpp-bench.json`), `${JSON.stringify(comparison(raw[size].pairs.value, 2), null, 2)}\n`);
      }
    }
  } finally {
    rmSync(work, { recursive: true });
  }
  report.problems = allProblems(report, option.enforce);
  writeFileSync(join(output, 'raw.json'), `${JSON.stringify(raw)}\n`);
  writeFileSync(join(output, 'summary.json'), `${JSON.stringify(report, null, 2)}\n`);
  for (const [size, result] of Object.entries(report.projects)) {
    for (const kind of Object.keys(targets)) {
      const { p50_ms, p95_ms, target_ms, met, failures, timeouts } = result[kind];
      process.stdout.write(`${size} ${kind}: p50 ${p50_ms} ms, p95 ${p95_ms} ms, target ${target_ms} ms, ${met ? 'met' : 'NOT MET'}, ${failures} failures, ${timeouts} timeouts\n`);
    }
  }
  if (report.builds?.baseline_refused_kicad) process.stdout.write(`inspect: NOT COMPARED, the earlier build refuses this KiCad, candidate p95 ${report.builds.candidate.p95_ms} ms\n`);
  else if (report.builds) process.stdout.write(`inspect: baseline p95 ${report.builds.baseline.p95_ms} ms, candidate p95 ${report.builds.candidate.p95_ms} ms\n`);
  for (const problem of report.problems) process.stdout.write(`problem ${problem}\n`);
  process.exitCode = report.problems.length > 0 ? 1 : 0;
}
