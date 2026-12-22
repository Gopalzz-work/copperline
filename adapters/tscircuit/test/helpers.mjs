// Shared test support. A missing prerequisite is a failure, never a skip.
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const here = dirname(fileURLToPath(import.meta.url));
export const adapterRoot = dirname(here);

export function copperline() {
  const path = process.env.COPPERLINE_EXE;
  if (!path) throw new Error('Set COPPERLINE_EXE to the installed copperline.');
  return path;
}

export function workspace(t) {
  const path = mkdtempSync(join(tmpdir(), 'copperline-adapter-test-'));
  t.after(() => rmSync(path, { recursive: true, force: true }));
  return path;
}

export const readJson = path => JSON.parse(readFileSync(path, 'utf8'));
export const designPath = name => join(here, 'designs', name);

export function runAdapter(args, environment = process.env) {
  const child = spawnSync(process.execPath,
    [join(adapterRoot, 'adapter.mjs'), ...args],
    { encoding: 'utf8', env: environment, timeout: 180_000 });
  return { status: child.status, report: JSON.parse(child.stdout),
    stderr: child.stderr };
}

/** Build TSX text. Return the exit status, the report and an output path. */
export function build(t, source, extra = []) {
  const work = workspace(t);
  const design = join(work, 'design.tsx');
  const out = join(work, 'out');
  writeFileSync(design, source);
  const result = runAdapter(['build', '--design', design, '--out', out,
    '--copperline', copperline(), ...extra]);
  return { ...result, design, out, file: name => join(out, name) };
}

export const board = body =>
  'export default () => (<board width="60mm" height="40mm" routingDisabled>' +
  `${body}</board>);\n`;

/** The graph that the installed engine reads, not the adapter's own view. */
export function inspect(path) {
  const child = spawnSync(copperline(), ['inspect', '--circuit-json', path],
    { encoding: 'utf8' });
  const report = JSON.parse(child.stdout);
  if (child.status !== 0) throw new Error(JSON.stringify(report.error));
  return report.graph;
}

/** One entry per part, in the form of test/expected. */
export function describe(path) {
  const graph = inspect(path);
  const rows = readJson(path);
  const parts = {};
  const pathOf = (instance, name) =>
    instance === '/' ? `/${name}` : `${instance}/${name}`;
  for (const part of graph.components) {
    const row = rows.find(item => item.type === 'source_component' &&
      item.source_component_id === part.source_component_id);
    const key = pathOf(part.instance_path, part.display_reference);
    if (key in parts) throw new Error(`Repeated path ${key}`);
    const units = {};
    const pins = {};
    for (const pin of graph.pins) {
      if (pin.instance_path !== part.instance_path ||
          pin.source_component_id !== part.source_component_id) continue;
      const port = rows.find(item => item.type === 'source_port' &&
        item.source_port_id === pin.source_port_id);
      (units[pin.unit] ??= []).push(pin.pin_number);
      pins[pin.pin_number] = { net: pin.net, hints: port.port_hints };
    }
    parts[key] = { part: row.manufacturer_part_number ?? null,
      resistance: row.resistance ?? null, units, pins };
  }
  return parts;
}
