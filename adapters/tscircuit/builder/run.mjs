// Evaluate one trusted TSX design inside the sandbox. Never run this file
// directly: it executes package code and design code.
// The Circuit JSON goes to file descriptor 3, exactly as tscircuit returns it.
// Exit status: 0 written, 3 design refused, 4 build failed.
import { readFileSync, writeSync } from 'node:fs';

const OUTPUT = 3;

function finish(status, message) {
  process.stderr.write(`${message}\n`);
  process.exitCode = status;
}

function writeAll(text) {
  const bytes = Buffer.from(text, 'utf8');
  let sent = 0;
  while (sent < bytes.length) sent += writeSync(OUTPUT, bytes, sent);
}

function compile(ts, source) {
  const result = ts.transpileModule(source, {
    fileName: 'design.tsx', reportDiagnostics: true,
    compilerOptions: { jsx: ts.JsxEmit.ReactJSX, module: ts.ModuleKind.CommonJS,
      target: ts.ScriptTarget.ES2022, esModuleInterop: true },
  });
  const messages = (result.diagnostics ?? []).map(item => {
    const place = item.file?.getLineAndCharacterOfPosition(item.start ?? 0);
    const text = ts.flattenDiagnosticMessageText(item.messageText, ' ');
    return `design.tsx:${(place?.line ?? 0) + 1}: ${text}`;
  });
  return { code: result.outputText, messages };
}

const nameOf = component =>
  component.props?.name ?? component.lowercaseComponentName ?? 'a block';

/** The first message that the check gives for a component or its children. */
function findState(component, check) {
  const found = check(component);
  if (found) return `${nameOf(component)} ${found}`;
  for (const child of component.children ?? []) {
    const inner = findState(child, check);
    if (inner) return inner;
  }
  return undefined;
}

/**
 * With one of these properties, on the component or on a block around it,
 * tscircuit renders the children in a separate circuit or takes them from
 * Circuit JSON. It then builds a reduced copy. The copy loses errors, fitted
 * states, part numbers and net scopes, and the original children are gone.
 * Each value counts, because tscircuit has its own idea of an empty one.
 */
const APART = ['circuitJson', '_subcircuitCachingEnabled'];

function renderedApart(component) {
  const property = APART.find(name => component.props?.[name] !== undefined);
  if (property) return `has ${property}`;
  // tscircuit sets this mark itself, whatever the reason was.
  return component._isInflatedFromCircuitJson
    ? 'was rendered apart from the design' : undefined;
}

/**
 * tscircuit writes no record for these properties, so the output alone would
 * show a normal fitted part. doNotPlace on a part has a record.
 */
function lostState({ props = {}, source_component_id: part }) {
  if (props.bomDisabled) return 'has bomDisabled';
  return props.doNotPlace && !part
    ? 'is not a part and has doNotPlace' : undefined;
}

/** Name each value of a part without a record. adapter.mjs reads the lines. */
function reportUnrecorded(component, path = '') {
  const inside = component.props?.name && component.parent !== component.root
    ? `${path}/${component.props.name}` : path;
  if (component.source_component_id) {
    for (const property of ['tolerance', 'powerRating']) {
      if (component.props?.[property] === undefined) continue;
      process.stderr.write(`copperline-unrecorded: ${inside} ${property}\n`);
    }
  }
  for (const child of component.children ?? []) reportUnrecorded(child, inside);
}

async function main() {
  const { default: ts } = await import('typescript');
  const { code, messages } = compile(ts,
    readFileSync('/input/design.tsx', 'utf8'));
  if (messages.length > 0) {
    finish(3, messages.join('\n'));
    return;
  }
  const React = await import('react');
  const jsx = await import('react/jsx-runtime');
  const core = await import('@tscircuit/core');
  const modules = new Map([['react', React], ['react/jsx-runtime', jsx],
    ['tscircuit', core], ['@tscircuit/core', core]]);
  const load = name => {
    if (!modules.has(name)) {
      throw new Error(`Import "${name}" is not in the supported subset.`);
    }
    return modules.get(name);
  };
  const module = { exports: {} };
  new Function('require', 'module', 'exports', code)(
    load, module, module.exports);
  const Design = module.exports.default;
  if (typeof Design !== 'function') {
    finish(3, 'design.tsx must have a default export that is a component.');
    return;
  }
  const circuit = new core.RootCircuit();
  circuit.add(React.createElement(Design));
  const refuse = found => finish(3,
    `design.tsx: ${found}. tscircuit drops this or its content silently.`);
  const early = findState(circuit, renderedApart);
  if (early) {
    refuse(early);
    return;
  }
  await circuit.renderUntilSettled();
  writeAll(JSON.stringify(circuit.getCircuitJson()));
  // Again, because an element in a property becomes a child only now.
  const lost = findState(circuit, renderedApart) ??
    findState(circuit, lostState);
  if (lost) refuse(lost);
  else reportUnrecorded(circuit);
}

try {
  await main();
} catch (error) {
  finish(4, error?.stack ?? String(error));
}
