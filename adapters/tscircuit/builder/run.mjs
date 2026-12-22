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

/**
 * tscircuit writes no record for these properties, so the output alone would
 * show a normal fitted part. doNotPlace on a part has a record.
 */
function lostState(component) {
  const props = component.props ?? {};
  const name = props.name ?? component.lowercaseComponentName ?? 'a block';
  if (props.bomDisabled) return `${name} has bomDisabled`;
  if (props.doNotPlace && !component.source_component_id) {
    return `${name} is not a part and has doNotPlace`;
  }
  for (const child of component.children ?? []) {
    const found = lostState(child);
    if (found) return found;
  }
  return undefined;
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
  await circuit.renderUntilSettled();
  writeAll(JSON.stringify(circuit.getCircuitJson()));
  const lost = lostState(circuit);
  if (lost) finish(3, `design.tsx: ${lost}. tscircuit drops this silently.`);
}

try {
  await main();
} catch (error) {
  finish(4, error?.stack ?? String(error));
}
