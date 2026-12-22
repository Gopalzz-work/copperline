#!/usr/bin/env node
// Optional authoring adapter: trusted TSX or a tscircuit export to the
// Circuit JSON subset of Copperline. See docs/tscircuit-adapter.md.
import { createHash } from 'node:crypto';
import { execFile } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync,
  statSync, writeFileSync } from 'node:fs';
import { constants, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { AdapterError, exitStatus } from './lib/errors.mjs';
import { diagnostics, normalize } from './lib/normalize.mjs';
import { IsolationError, checkHost, defaultLimits, runSandbox }
  from './lib/sandbox.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const MAX_DESIGN = 256 * 1024;
const MAX_UNITS = 1024 * 1024;
const usage = `Usage:
  adapter.mjs build --design FILE.tsx --out DIR [options]
  adapter.mjs normalize --circuit-json FILE.json --out DIR [options]
Options:
  --units FILE.json   Explicit graphical units (copperline.unit-mapping.v1)
  --copperline PATH   Check the result with copperline inspect
  --packages DIR      Directory with the installed node_modules (build only)
"normalize" runs no package code and needs no isolation.`;

const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');
const invalid = (reason, message, recovery) =>
  new AdapterError('invalid_input', reason, message, recovery);

function readInput(path, limit) {
  let state;
  try {
    state = statSync(path);
  } catch (error) {
    throw invalid('unreadable_input', `Cannot read ${path} (${error.code}).`);
  }
  if (!state.isFile() || state.size > limit) {
    throw invalid('unreadable_input',
      `${path} is not a regular file of at most ${limit} bytes.`);
  }
  return readFileSync(path);
}

function parseJson(bytes, reason, what) {
  try {
    return JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes));
  } catch (error) {
    throw invalid(reason, `${what} is not valid JSON: ${error.message}`);
  }
}

/** The installed package tree must be the tree that the lockfile names. */
function checkPackages(directory) {
  const lock = readFileSync(join(here, 'package-lock.json'));
  const recovery = 'Run "npm ci --ignore-scripts" in adapters/tscircuit, or ' +
    'use prebuilt Circuit JSON: copperline inspect --circuit-json <file>.';
  const installed = join(directory, 'node_modules', '.package-lock.json');
  if (!existsSync(installed)) {
    throw new AdapterError('environment', 'packages_missing',
      'The pinned packages are not installed.', recovery);
  }
  const want = Object.entries(JSON.parse(lock).packages)
    .filter(([path]) => path !== '');
  const have = JSON.parse(readFileSync(installed)).packages;
  const wanted = new Map(want);
  const same = Object.keys(have).every(path => wanted.has(path)) &&
    want.every(([path, item]) => (path in have
      ? have[path].version === item.version &&
        have[path].integrity === item.integrity
      : item.optional === true));
  if (!same) {
    throw new AdapterError('environment', 'packages_mismatch',
      'The installed packages differ from package-lock.json.', recovery);
  }
  return sha256(lock);
}

/**
 * The files of one run. Each file gets its final name only when it is complete,
 * so that a full disk or a killed process never leaves a cut file with it.
 */
class Output {
  constructor(directory) {
    this.directory = directory;
    this.staged = new Set();
  }

  partial(name) {
    return join(this.directory, `${name}.partial`);
  }

  stage(name, bytes) {
    this.staged.add(name);
    writeFileSync(this.partial(name), bytes, { flag: 'wx', flush: true });
  }

  commit(name) {
    renameSync(this.partial(name), join(this.directory, name));
    this.staged.delete(name);
  }

  save(name, bytes) {
    this.stage(name, bytes);
    this.commit(name);
  }

  /** Remove each incomplete file and a report of success. */
  retract() {
    for (const name of this.staged) rmSync(this.partial(name), { force: true });
    this.staged.clear();
    rmSync(join(this.directory, 'report.json'), { force: true });
  }
}

async function runBuilder(design, packages, signal) {
  const input = mkdtempSync(join(tmpdir(), 'copperline-design-'));
  try {
    writeFileSync(join(input, 'design.tsx'), design);
    return await runSandbox({ builder: join(here, 'builder'),
      modules: join(packages, 'node_modules'), input, script: 'run.mjs',
      signal });
  } finally {
    rmSync(input, { recursive: true });
  }
}

function checkBuilder(run) {
  if (run.stopped === 'timeout') {
    throw new AdapterError('timeout', 'timeout',
      `The builder did not finish in ${defaultLimits.wallMs} ms.`);
  }
  if (run.stopped) {
    throw new AdapterError('builder_failed', run.stopped,
      'The builder wrote more output than the limit.');
  }
  if (run.code === 0 && run.output.length > 0) return;
  const lines = run.stderr.toString().trim().split('\n');
  if (run.code === 3) {
    // Without the messages of React and of the design itself.
    throw invalid('invalid_design',
      lines.filter(line => line.startsWith('design.tsx:')).join(' '));
  }
  throw new AdapterError('builder_failed', 'builder_failed',
    `The builder stopped with ${run.signal ?? `status ${run.code}`} and ` +
    `${run.output.length} bytes of output. ${lines[0]}`);
}

/** Values of parts for which tscircuit writes no record. See run.mjs. */
function unrecorded(stderr) {
  const lines = stderr.toString()
    .matchAll(/^copperline-unrecorded: (\S+) (tolerance|powerRating|laser)$/gm);
  return Array.from(lines, ([, part, property]) => ({
    reason: 'property_without_record',
    message: `${part} has ${property}. tscircuit writes no record for it, so ` +
      'the design file does not have it.' }));
}

async function checkEngine(program, path, signal) {
  if (!program) return { status: 'NOT CHECKED' };
  const child = await new Promise(done => {
    execFile(resolve(program), ['inspect', '--circuit-json', path],
      { shell: false, timeout: 60_000, maxBuffer: 64 * 1024 * 1024, signal,
        killSignal: 'SIGKILL' },
      (error, stdout) => done({ status: error ? error.code : 0, stdout }));
  });
  signal.throwIfAborted();
  let answer;
  try {
    answer = JSON.parse(child.stdout);
  } catch {
    answer = undefined;
  }
  if (child.status === 0 && answer?.ok === true) {
    return { status: 'PASS', summary: answer.summary };
  }
  if (child.status === 2 && answer?.error) {
    throw invalid('engine_refused',
      `copperline refused the design: ${answer.error.reason}. ` +
      answer.error.message);
  }
  throw new AdapterError('builder_failed', 'engine_failed',
    `${program} gave no valid report (status ${child.status}).`,
    'Give the path of an installed copperline.');
}

function command(argv) {
  const { positionals, values } = parseArgs({ args: argv, strict: true,
    allowPositionals: true, options: Object.fromEntries(['design',
      'circuit-json', 'out', 'units', 'copperline', 'packages']
      .map(name => [name, { type: 'string', multiple: true }])) });
  for (const [name, given] of Object.entries(values)) {
    if (given.length !== 1 || given[0] === '') {
      throw new Error(`--${name} needs exactly one value`);
    }
    [values[name]] = given;
  }
  const [operation] = positionals;
  const source = { build: 'design', normalize: 'circuit-json' }[operation];
  const other = { build: 'circuit-json', normalize: 'design' }[operation];
  if (positionals.length !== 1 || !source || !values[source] ||
      values[other] !== undefined || !values.out ||
      (operation === 'normalize' && values.packages !== undefined)) {
    throw new Error('missing or conflicting arguments');
  }
  return { operation, source: values[source], ...values };
}

async function main(argv, report, signal, state) {
  let request;
  try {
    request = command(argv);
  } catch (error) {
    throw invalid('usage', `${error.message}\n${usage}`, 'Correct the command.');
  }
  report.operation = request.operation;
  const out = resolve(request.out);
  if (existsSync(out)) {
    throw invalid('output_exists', `${out} already exists.`,
      'Give a new output directory. The adapter never overwrites a result.');
  }
  if (!statSync(dirname(out), { throwIfNoEntry: false })?.isDirectory()) {
    throw invalid('invalid_output', `${dirname(out)} is not a directory.`,
      'Create the parent directory first.');
  }
  const building = request.operation === 'build';
  const input = readInput(request.source,
    building ? MAX_DESIGN : defaultLimits.outputBytes);
  report.input_sha256 = sha256(input);
  const units = request.units && parseJson(readInput(request.units, MAX_UNITS),
    'invalid_unit_mapping', 'The unit mapping file');
  let raw = input;
  let run;
  if (building) {
    checkHost();
    const packages = resolve(request.packages ?? here);
    report.packages_lock_sha256 = checkPackages(packages);
    report.node = process.version;
    run = await runBuilder(input, packages, signal);
    signal.throwIfAborted();
    raw = run.output;
  }
  mkdirSync(out);
  report.out = out;
  const output = new Output(out);
  state.output = output;
  const save = (name, bytes) => {
    output.save(name, bytes);
    report.files[name] = sha256(bytes);
  };
  if (run) {
    save('builder-output.json', raw);
    save('builder-stdout.log', run.stdout);
    save('builder-stderr.log', run.stderr);
    checkBuilder(run);
    report.warnings.push(...unrecorded(run.stderr));
  }
  const records = parseJson(raw, 'invalid_document', 'The builder output');
  report.builder = { ...diagnostics(records), circuit_json_writer:
    (Array.isArray(records) ? records : []).find(row =>
      row?.type === 'source_project_metadata')?.software_used_string ?? null };
  const result = normalize(records, units);
  Object.assign(report, result.report);
  report.warnings.push(...result.warnings);
  const name = 'design.circuit.json';
  const design = `${JSON.stringify(result.records, null, 1)}\n`;
  output.stage(name, design);
  report.engine = await checkEngine(request.copperline, output.partial(name),
    signal);
  if (report.engine.status !== 'PASS') {
    report.warnings.push({ reason: 'engine_not_checked', message:
      'The engine has not checked this design. Use --copperline, or run ' +
      'copperline inspect --circuit-json on the result.' });
  }
  report.files[name] = sha256(design);
  report.ok = true;
  // The design comes last: when it exists, its report exists and says ok. A kill
  // between the two leaves a report that says ok and design.circuit.json.partial.
  output.save('report.json', `${JSON.stringify(report)}\n`);
  output.commit(name);
}

function classifyError(error) {
  if (error instanceof AdapterError) return error;
  if (error instanceof IsolationError) {
    return { category: 'environment', reason: 'isolation_unavailable',
      recovery: 'Use prebuilt Circuit JSON.' };
  }
  if (error.syscall) {
    return { category: 'environment', reason: 'io_failed',
      recovery: 'Examine the free space and the permissions. Then use a new ' +
        'output directory.' };
  }
  return { category: 'internal_error', reason: 'internal_error',
    recovery: 'Report this defect.' };
}

/** Replace what the run wrote by a report of the failure. */
function fail(error, report, output, stopped) {
  const known = stopped
    ? { category: 'interrupted', reason: 'interrupted',
      recovery: 'Run the command again with a new output directory.' }
    : classifyError(error);
  const code = exitStatus[known.category] +
    (stopped ? constants.signals[stopped] : 0);
  report.ok = false;
  delete report.files['design.circuit.json'];
  report.error = { category: known.category, code, reason: known.reason,
    message: stopped ? `${stopped} stopped the adapter.` : error.message,
    recovery: known.recovery };
  process.exitCode = code;
  if (!output) return;
  try {
    output.retract();
    output.save('report.json', `${JSON.stringify(report)}\n`);
  } catch (second) {
    report.error.message +=
      ` The report file is missing too: ${second.message}`;
  }
}

const report = { schema: 'copperline.tscircuit-adapter.v1', ok: false,
  operation: null, files: {}, engine: { status: 'NOT CHECKED' }, warnings: [] };
const control = new AbortController();
for (const name of ['SIGINT', 'SIGTERM', 'SIGHUP']) {
  process.on(name, () => control.abort(name));
}
const state = {};
try {
  await main(process.argv.slice(2), report, control.signal, state);
} catch (error) {
  fail(error, report, state.output, control.signal.reason);
}
for (const { message } of report.warnings) {
  process.stderr.write(`warning: ${message}\n`);
}
process.stdout.write(`${JSON.stringify(report)}\n`);
