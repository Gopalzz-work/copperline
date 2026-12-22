// Evaluate one trusted TSX design inside the sandbox. Never run this file
// directly: it executes package code and design code.
// The Circuit JSON goes to file descriptor 3, exactly as tscircuit returns it.
// Exit status: 0 written, 3 design refused, 4 build failed.
import { readFileSync, writeSync } from 'node:fs';
import { findCut, findLost, findUnexported, findUnused, nameOf, tree }
  from './complete.mjs';
import { findUnconnected } from './connections.mjs';
import { designModules, designTimers, notComponent, watchReact }
  from './react.mjs';

const OUTPUT = 3;

/** Stop at once, because React or the design can have more work to do. */
function finish(status, message) {
  writeSync(2, `${message}\n`);
  process.exit(status);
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
    for (const property of ['tolerance', 'powerRating', 'laser']) {
      if ((component.props?.[property] ?? false) === false) continue;
      process.stderr.write(`copperline-unrecorded: ${inside} ${property}\n`);
    }
  }
  for (const child of component.children ?? []) reportUnrecorded(child, inside);
}

class Refusal extends Error {}

const refuseIf = found => {
  if (found) throw new Refusal(found);
};

/**
 * Run one step. Refuse if React needs, or needed, more than one render, or if
 * tscircuit cut a tree. These can also be the cause of a failure.
 */
async function renderOnce(watch, step) {
  let failure;
  try {
    await step();
  } catch (error) {
    failure = error;
  }
  refuseIf(watch.impure(failure));
  refuseIf(findCut(watch));
  if (failure) throw failure;
}

function refuseSilent(components, ...checks) {
  for (const check of checks) {
    for (const component of components) {
      const found = check(component);
      if (!found) continue;
      throw new Refusal(`${nameOf(component)} ${found}. ` +
        'tscircuit drops this or its content silently.');
    }
  }
}

/** Give the default export of the design. */
function evaluate(React, code, load) {
  let run;
  try {
    run = new Function('require', 'module', 'exports',
      ...Object.keys(designTimers), code);
  } catch (error) {
    // For example "await" outside a function.
    throw new Refusal(`${error.message}.`);
  }
  const module = { exports: {} };
  run(load, module, module.exports, ...Object.values(designTimers));
  refuseIf(notComponent(React, module.exports.default));
  return module.exports.default;
}

async function main() {
  const { default: ts } = await import('typescript');
  const { code, messages } = compile(ts,
    readFileSync('/input/design.tsx', 'utf8'));
  if (messages.length > 0) {
    finish(3, messages.join('\n'));
  }
  const watch = watchReact();
  const React = await import('react');
  const core = await import('@tscircuit/core');
  const Design = evaluate(React, code,
    designModules(React, await import('react/jsx-runtime'), core));
  const circuit = new core.RootCircuit();
  await renderOnce(watch, () => circuit.add(React.createElement(Design)));
  if (!circuit.children[0]) throw new Refusal('The design is empty.');
  refuseSilent(tree(circuit), renderedApart);
  await renderOnce(watch, () => circuit.renderUntilSettled());
  const records = circuit.getCircuitJson();
  writeAll(JSON.stringify(records));
  // Again, because an element in a property becomes a child only now. A chip
  // does not take a port that it already has, so "made" has more than the tree.
  refuseSilent(new Set([...tree(circuit), ...watch.made.keys()]),
    renderedApart, lostState, findUnconnected);
  // After an error, tscircuit removes parts. adapter.mjs refuses each record
  // of this form and gives its message, which tells more.
  if (!records.some(({ type }) => type.endsWith('_error'))) {
    refuseIf(findLost(circuit, watch.made));
    refuseIf(findUnused(circuit, watch.rendered, React.isValidElement));
    refuseIf(findUnexported(circuit, records));
  }
  reportUnrecorded(circuit);
}

try {
  await main();
} catch (error) {
  if (error instanceof Refusal) finish(3, `design.tsx: ${error.message}`);
  else finish(4, error?.stack ?? String(error));
}
