// Designs that need more than one render, and the React that is supported.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { assertRefused, board, build, component, describe, resistor }
  from './helpers.mjs';

// tscircuit renders a design once and ignores each later change of React.
const later = (effect, parts) => component(
  `import { useState, ${effect} } from 'react';`,
  `const [on, set] = useState(false); ${effect}(() => set(true), []);`, parts);
const oneState = 'React.useState(0);';
const plain = resistor('R1');

for (const [name, source, found] of [
  ['an effect that adds a part',
    later('useEffect', `${plain}{on && ${resistor('R2')}}`), 'useState'],
  ['an effect that changes a resistance', later('useEffect',
    `<resistor name="R1" resistance={on ? '1k' : '10k'} footprint="0603" />`),
  'useState'],
  ['an effect that changes a net', later('useEffect',
    resistor('R1', "connections={{ pin1: on ? 'net.B' : 'net.A' }}")),
  'useState'],
  ['an effect that sets doNotPlace',
    later('useEffect', resistor('R1', 'doNotPlace={on}')), 'useState'],
  ['an effect that removes a part',
    later('useEffect', `${plain}{!on && ${resistor('R2')}}`), 'useState'],
  ['a layout effect', later('useLayoutEffect',
    `${plain}{on && ${resistor('R2')}}`), 'useState'],
  ['a state without an effect', component("import React from 'react';",
    oneState, plain), 'useState'],
  ['an effect without a state', component("import { useEffect } from 'react';",
    'useEffect(() => {});', plain), 'useEffect'],
  ['Suspense', component("import { Suspense } from 'react';", '',
    `<Suspense fallback={${resistor('R9')}}>${plain}</Suspense>`), 'Suspense'],
  ['a class component', component("import React from 'react';\nclass Part " +
    `extends React.Component { render() { return ${plain}; } }`, '',
  '<Part />'), 'Component'],
  ...['PureComponent', 'StrictMode', 'lazy', 'use', 'useReducer', 'useId',
    'useDeferredValue', 'useTransition', 'startTransition',
    'useSyncExternalStore', 'useInsertionEffect', 'useImperativeHandle',
    'useOptimistic', 'useActionState', 'act', 'notInReact',
    '__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE']
    .map(item => [`a read of ${item}`,
      component("import React from 'react';", `void React.${item};`, plain),
      item]),
  ['a hook from a named import with another name', component(
    "import { useState as keep } from 'react';", 'keep(0);', plain),
  'useState'],
  ['a hook from a namespace import', component(
    "import * as React from 'react';", oneState, plain), 'useState'],
  ['a hook from both import forms', component(
    "import React, { useMemo } from 'react';", `useMemo(() => 1, []); ${
      oneState}`, plain), 'useState'],
  ['a hook from the default of a namespace', component(
    "import * as All from 'react'; const React = (All as any).default;",
    oneState, plain), 'useState'],
  ['a hook from require', component("const React = require('react');",
    oneState, plain), 'useState'],
  ['a hook from import()', component(
    "import('react').then(React => React.useState);", '', plain), 'useState'],
  ['a hook that the design catches', component("import React from 'react';",
    `try { ${oneState} } catch {}`, plain), 'useState'],
  ['a hook of tscircuit', component(
    "import { useRenderedCircuit } from 'tscircuit';",
    'useRenderedCircuit(null as any);', plain), 'useRenderedCircuit'],
  ['a hook of @tscircuit/core', component(
    "import * as core from '@tscircuit/core';",
    'core.useRenderedCircuit(null as any);', plain), 'useRenderedCircuit'],
  ['a name that the JSX module does not have', component(
    "import * as jsx from 'react/jsx-runtime';", 'void (jsx as any).jsxDEV;',
    plain), 'jsxDEV'],
]) {
  test(`refuse ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.ok(result.report.error.message.startsWith(`design.tsx: "${found}" ` +
      'of "'), result.report.error.message);
    assert.equal(readFileSync(result.file('builder-output.json')).length, 0);
  });
}

for (const name of ['react/jsx-dev-runtime', 'react/compiler-runtime',
  'react/index.js', 'react-dom', 'react-reconciler', 'jscad-fiber']) {
  test(`refuse an import of ${name}`, t => {
    const result = build(t, component(`import * as all from '${name}';`,
      'void all;', plain));
    assertRefused(result, 2, 'invalid_design');
    assert.equal(result.report.error.message, `design.tsx: Import "${name}" ` +
      'is not in the supported subset.');
  });
}

// These designs do not read a refused name of a module. The check of the
// rendered tree must find them.
const hidden = 'const React = (process as any).getBuiltinModule("module")' +
  '.createRequire("/app/builder/run.mjs")("react");';
const late = `const Late = async () => ${resistor('R2')};`;
for (const [name, source, found] of [
  ['a hidden effect that adds a part', component(hidden,
    'const [on, set] = React.useState(false); ' +
      'React.useEffect(() => set(true), []);',
    `${plain}{on && ${resistor('R2')}}`), /uses useState/],
  ['a hidden effect that removes a part', component(hidden,
    'const [on, set] = React.useState(false); ' +
      'React.useEffect(() => set(true), []);',
    `${plain}{!on && ${resistor('R2')}}`), /uses useState/],
  ['a hidden effect in a footprint', component(`${hidden}\nconst Land = () => ` +
    '{ React.useEffect(() => {}); return <footprint><smtpad portHints=' +
    '{["pin1"]} shape="rect" width="1mm" height="1mm" /></footprint>; };', '',
  '<resistor name="R1" resistance="1k" footprint={<Land />} />'),
  /Land uses useEffect/],
  ['a hidden hook in memo', component(`${hidden}\nconst Part = React.memo(` +
    `() => { React.useState(0); return ${plain}; });`, '',
  `${resistor('R2')}<Part />`),
  /uses useState/],
  ['a hidden Suspense', component(hidden, '',
    `<React.Suspense fallback={null}>${plain}</React.Suspense>`),
  /special React element/],
  ['a hidden StrictMode', component(hidden, '',
    `<React.StrictMode>${plain}</React.StrictMode>`), /special React element/],
  ['a class component of its own', component('function Part(this: any) {}\n' +
    'Part.prototype.isReactComponent = {};\nPart.prototype.render = ' +
    `function () { return ${plain}; };`, '', '<Part />'),
  /Part is a class component/],
  ['an async component', component(late, '', `${plain}<Late />`),
    /waits for a promise/],
  ['an async design', `export default async () => (<board>${plain}</board>);`,
    /waits for a promise/],
  ['a component that throws a promise', component('const Late = () => ' +
    '{ throw new Promise(() => {}); };', '', `${plain}<Late />`),
  /waits for a promise/],
  ['a promise between the parts', component('', '',
    `${plain}{Promise.resolve(${resistor('R2')}) as any}`),
  /waits for a promise/],
  ['an async footprint', component('const Land = async () => <footprint />;',
    '', '<resistor name="R1" resistance="1k" footprint={<Land />} />'),
  /waits for a promise/],
  ['await outside a function', `const v = await Promise.resolve('1k');\n${
    board(plain)}`, /await is only valid/],
  ...['setTimeout', 'setInterval', 'setImmediate', 'queueMicrotask']
    .map(timer => [timer, component(`let v = '1k'; ${timer}(() => { v = ` +
      "'2k'; });", '', plain), new RegExp(`${timer} is not in the`)]),
]) {
  test(`refuse ${name}`, t => {
    const result = build(t, source);
    assertRefused(result, 2, 'invalid_design');
    assert.match(result.report.error.message, found);
    assert.match(result.report.error.message, /^design\.tsx: [^\n]+$/);
  });
}

test('pure React works in each import form', t => {
  const result = build(t, `import React, { Children, Fragment, cloneElement,
    createContext, forwardRef, isValidElement, memo, useCallback, useContext,
    useMemo, useRef } from 'react';
  import * as All from 'react';
  import type { ReactNode } from 'react';
  import { createElement, sel, useResistor } from 'tscircuit';
  const { createElement: make } = require('react');
  const Net = createContext('DEFAULT');
  const Leaf = memo(({ name }: { name: string }) => {
    const net = useContext(Net);
    const pins = useMemo(() => ({ pin1: 'net.' + net }), [net]);
    const land = useCallback(() => '0603', []);
    const value = useRef('1k');
    return <resistor name={name} resistance={value.current}
      footprint={land()} connections={pins} />;
  });
  const Link = forwardRef((props: any, ref: any) =>
    <resistor ref={ref} footprint="0603" {...props} />);
  const Same = ({ children }: { children: ReactNode }) => <Fragment>
    {Children.map(children, child => isValidElement(child)
      ? cloneElement(child as any, { resistance: '5k' }) : child)}</Fragment>;
  export default () => {
    const R8 = useResistor('R8', { resistance: '8k', footprint: '0603' });
    return (<board width="60mm" height="40mm" routingDisabled>
      <Net.Provider value="A"><Leaf name="R1" /></Net.Provider>
      <All.Fragment><Leaf name="R2" /></All.Fragment>
      <Net.Consumer>{net => <Link name="R3" resistance="3k"
        connections={{ pin1: 'net.' + net, pin2: sel.net.B }} />}</Net.Consumer>
      <Same><Link name="R4" resistance="1k" /></Same>
      {React.createElement('resistor',
        { name: 'R5', resistance: '6k', footprint: '0603' } as any)}
      {make('resistor', { name: 'R6', resistance: '6k', footprint: '0603' })}
      {createElement('resistor',
        { name: 'R7', resistance: '7k', footprint: '0603' } as any)}
      <R8 pin1="net.A" />
    </board>);
  };`);
  assert.equal(result.status, 0, JSON.stringify(result.report));
  const parts = describe(result.file('design.circuit.json'));
  assert.deepEqual(Object.entries(parts).map(([path, part]) =>
    [path, part.resistance, part.pins[1].net, part.pins[2].net]).sort(), [
    ['/R1', 1000, 'A', null], ['/R2', 1000, 'DEFAULT', null],
    ['/R3', 3000, 'DEFAULT', 'B'], ['/R4', 5000, null, null],
    ['/R5', 6000, null, null], ['/R6', 6000, null, null],
    ['/R7', 7000, null, null], ['/R8', 8000, 'A', null]]);
});
