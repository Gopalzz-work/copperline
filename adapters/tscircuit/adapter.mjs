#!/usr/bin/env node
// Optional authoring adapter: trusted TSX or a tscircuit export to the
// Circuit JSON subset of Copperline. See docs/tscircuit-adapter.md.
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync,
  writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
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
  --packages DIR      Directory with the installed node_modules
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

async function runBuilder(design, packages) {
  const input = mkdtempSync(join(tmpdir(), 'copperline-design-'));
  try {
    writeFileSync(join(input, 'design.tsx'), design);
    return await runSandbox({ builder: join(here, 'builder'),
      modules: join(packages, 'node_modules'), input, script: 'run.mjs' });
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
  if (run.code === 3) throw invalid('invalid_design', lines.join(' '));
  throw new AdapterError('builder_failed', 'builder_failed',
    `The builder stopped with ${run.signal ?? `status ${run.code}`} and ` +
    `${run.output.length} bytes of output. ${lines[0]}`);
}

function checkEngine(program, path) {
  if (!program) return { status: 'NOT CHECKED' };
  const child = spawnSync(resolve(program), ['inspect', '--circuit-json', path],
    { shell: false, timeout: 60_000, maxBuffer: 64 * 1024 * 1024 });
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
      .map(name => [name, { type: 'string' }])) });
  const [operation] = positionals;
  const source = { build: 'design', normalize: 'circuit-json' }[operation];
  const other = { build: 'circuit-json', normalize: 'design' }[operation];
  if (positionals.length !== 1 || !source || !values[source] ||
      values[other] !== undefined || !values.out) {
    throw new Error('missing or conflicting arguments');
  }
  return { operation, source: values[source], ...values };
}

async function main(argv, report) {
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
    run = await runBuilder(input, packages);
    raw = run.output;
  }
  mkdirSync(out);
  report.out = out;
  const save = (name, bytes) => {
    writeFileSync(join(out, name), bytes, { flag: 'wx' });
    report.files[name] = sha256(bytes);
  };
  if (run) {
    save('builder-output.json', raw);
    save('builder-stdout.log', run.stdout);
    save('builder-stderr.log', run.stderr);
    checkBuilder(run);
  }
  const records = parseJson(raw, 'invalid_document', 'The builder output');
  report.builder = { ...diagnostics(records), circuit_json_writer:
    (Array.isArray(records) ? records : []).find(row =>
      row?.type === 'source_project_metadata')?.software_used_string ?? null };
  const result = normalize(records, units);
  report.rules = result.rules;
  report.assumptions = result.assumptions;
  const design = `${JSON.stringify(result.records, null, 1)}\n`;
  const staging = mkdtempSync(join(tmpdir(), 'copperline-design-'));
  try {
    const candidate = join(staging, 'design.circuit.json');
    writeFileSync(candidate, design);
    report.engine = checkEngine(request.copperline, candidate);
  } finally {
    rmSync(staging, { recursive: true });
  }
  save('design.circuit.json', design);
}

const report = { schema: 'copperline.tscircuit-adapter.v1', ok: false,
  operation: null, files: {}, engine: { status: 'NOT CHECKED' } };
try {
  await main(process.argv.slice(2), report);
  report.ok = true;
} catch (error) {
  const known = error instanceof IsolationError
    ? { category: 'environment', reason: 'isolation_unavailable',
      recovery: 'Use prebuilt Circuit JSON.' }
    : error instanceof AdapterError ? error
      : { category: 'internal_error', reason: 'internal_error',
        recovery: 'Report this defect.' };
  report.error = { category: known.category, code: exitStatus[known.category],
    reason: known.reason, message: error.message, recovery: known.recovery };
  process.exitCode = report.error.code;
}
const text = `${JSON.stringify(report)}\n`;
if (report.out) writeFileSync(join(report.out, 'report.json'), text);
process.stdout.write(text);
