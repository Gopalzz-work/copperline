// tscircuit renders a design once and then reads the parts. It ignores each
// later change that React makes. Therefore a design gets only the pure part of
// React, and a second check examines what React really rendered.
import { writeSync } from 'node:fs';
import Module, { createRequire } from 'node:module';

const PURE = ['Children', 'Fragment', 'cloneElement', 'createContext',
  'createElement', 'forwardRef', 'isValidElement', 'memo', 'useCallback',
  'useContext', 'useMemo', 'useRef'];
const RULE = 'tscircuit renders a design once, so state, effects, promises, ' +
  'timers and class components are not supported.';

/** Stop at once, so that the design cannot catch the refusal. */
function stop(message) {
  writeSync(2, `design.tsx: ${message}\n`);
  process.exit(3);
}

/** A module with only these names. A read of another name ends the build. */
function restricted(module, allowed, reason) {
  const names = Object.assign(Object.create(null), allowed,
    { __esModule: true });
  const view = new Proxy(names, {
    get(target, name) {
      // import() asks for "then". Symbols come from the language itself.
      if (typeof name === 'symbol' || name === 'then' || name in target) {
        return target[name];
      }
      return stop(`"${name}" of "${module}" is not in the supported subset. ` +
        reason);
    },
  });
  names.default = view;
  Object.freeze(names);
  return view;
}

/** The timers of a design. A later change does not reach the parts. */
export const designTimers = Object.fromEntries(['setTimeout', 'setInterval',
  'setImmediate', 'queueMicrotask'].map(name => [name, () =>
  stop(`${name} is not in the supported subset. ${RULE}`)]));

/** The modules that a design can import. Each other name ends the build. */
export function designModules(React, jsx, core) {
  const { useRenderedCircuit, ...parts } = core; // It has state and an effect.
  const pure = Object.fromEntries(PURE.map(name => [name, React[name]]));
  const builder = restricted('tscircuit', parts, RULE);
  const modules = new Map([
    ['react', restricted('react', pure, RULE)],
    ['react/jsx-runtime', restricted('react/jsx-runtime',
      { Fragment: jsx.Fragment, jsx: jsx.jsx, jsxs: jsx.jsxs }, RULE)],
    ['tscircuit', builder], ['@tscircuit/core', builder]]);
  return name => modules.get(name) ??
    stop(`Import "${name}" is not in the supported subset.`);
}

// Numbers of the fiber kinds in react-reconciler 0.32.0 that need one render.
const COMPONENTS = new Set([0, 11, 15]); // Function, forwardRef, simple memo.
const PLAIN = new Set([3, 5, 6, 7, 9, 10, 14]); // Root, element, text,
// fragment, context consumer, context provider, memo.
const PURE_HOOKS = new Set(PURE.filter(name => name.startsWith('use')));

function impure(fiber) {
  const name = fiber.type?.displayName || fiber.type?.name || 'a component';
  if (!COMPONENTS.has(fiber.tag)) {
    return PLAIN.has(fiber.tag) ? undefined
      : `${name} is a class component or a special React element`;
  }
  // React records the names in its development build. Without them, a hook
  // with a stored value counts as a wrong one.
  const hooks = fiber._debugHookTypes ??
    (fiber.memoizedState === null ? [] : ['an unknown hook']);
  const hook = hooks.find(item => !PURE_HOOKS.has(item));
  return hook && `${name} uses ${hook}`;
}

function impureRoot(root) {
  if (root.current.child === null) {
    return root.suspendedLanes === 0 ? undefined
      : 'a component waits for a promise';
  }
  const open = [root.current];
  while (open.length > 0) {
    const fiber = open.pop();
    const found = impure(fiber);
    if (found) return found;
    if (fiber.sibling) open.push(fiber.sibling);
    if (fiber.child) open.push(fiber.child);
  }
  return root.pendingLanes === 0 ? undefined
    : 'React has a change that is not rendered';
}

/** React leaves out such a child and only prints a message. */
function watchIgnoredChildren() {
  const print = console.error;
  const seen = [];
  console.error = (...given) => {
    const [kind] = /^(?:Functions|Symbols)(?= are not valid as a React child)/
      .exec(String(given[0])) ?? [];
    if (kind) seen.push(kind);
    print(...given);
  };
  return seen;
}

/**
 * Record what React renders. Call this before the first import of tscircuit.
 * "made" has each component with the parent that React gave it, also if the
 * parent did not take it. "containers" has the top level of each tree, and
 * "rendered" has each element that tscircuit gave to React. "empty" gives
 * each of them that gave nothing.
 * "impure" gives the first use of React that needs a second render, also if
 * the design got it without an import.
 */
export function watchReact() {
  const require = createRequire(import.meta.url);
  const make = require('react-reconciler');
  const path = require.resolve('react-reconciler');
  const roots = [];
  const made = new Map();
  const containers = [];
  const rendered = new Set();
  const ignored = watchIgnoredChildren();
  // A new module object, because an import ignores changed exports.
  const module = Object.assign(new Module(path),
    { filename: path, loaded: true });
  require.cache[path] = module;
  module.exports = config => {
    const renderer = make({ ...config, createInstance: (...given) => {
      const instance = config.createInstance(...given);
      made.set(instance, undefined);
      return instance;
    }, appendInitialChild: (parent, child) => {
      if (made.has(child)) made.set(child, parent);
      return config.appendInitialChild(parent, child);
    } });
    const { createContainer, updateContainerSync } = renderer;
    renderer.createContainer = (container, ...given) => {
      const root = createContainer(container, ...given);
      roots.push(root);
      containers.push(container);
      return root;
    };
    renderer.updateContainerSync = (element, ...given) => {
      rendered.add(element);
      return updateContainerSync(element, ...given);
    };
    return renderer;
  };
  const impure = failure => {
    if (roots.length === 0) {
      throw failure ?? new Error('No React tree was recorded.');
    }
    for (const root of roots) {
      const found = impureRoot(root);
      if (found) return `${found}. ${RULE}`;
    }
    return ignored.length === 0 ? undefined
      : `${ignored[0]} are not valid as a child. React leaves them out.`;
  };
  // React keeps the element of a render that did not fail.
  const empty = () => new Set(roots.filter((root, i) =>
    containers[i].children.length === 0)
    .map(root => root.current.memoizedState?.element).filter(Boolean));
  return { made, containers, rendered, empty, impure };
}

const WRAPPED = [Symbol.for('react.memo'), Symbol.for('react.forward_ref')];

/** Tell why a value is not a component, or give undefined. */
export function notComponent(React, value) {
  if (typeof value === 'function' || WRAPPED.includes(value?.$$typeof)) {
    return undefined;
  }
  return React.isValidElement(value)
    ? 'The default export is an element. Export a component, for example ' +
      '"export default () => <board />".'
    : 'The default export must be a component.';
}
