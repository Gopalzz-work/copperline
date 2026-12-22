// The isolation itself, tested with programs that try to break it. Most tests
// switch the Node permission model off, so that they prove the kernel boundary.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { copyFileSync, mkdirSync, readFileSync, readdirSync, writeFileSync }
  from 'node:fs';
import { createServer } from 'node:net';
import { homedir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { IsolationError, checkHost, defaultLimits, runSandbox,
  sandboxArguments } from '../lib/sandbox.mjs';
import { adapterRoot, designPath, here, runAdapter, workspace }
  from './helpers.mjs';

const kernelOnly = [];
function request(t, script, args, more = {}) {
  const input = workspace(t);
  writeFileSync(join(input, 'design.tsx'), 'the design');
  return { builder: join(here, 'probes'), modules: join(here, 'probes'), input,
    script, arguments: args, nodeFlags: kernelOnly, ...more };
}
const strain = (t, kind, limits, more) =>
  runSandbox(request(t, 'strain.mjs', [kind], { limits, ...more }));

/** Command lines of live processes that contain the text. */
function processesWith(text) {
  return readdirSync('/proc').filter(name => /^\d+$/.test(name)).filter(pid => {
    try {
      return readFileSync(`/proc/${pid}/cmdline`, 'utf8').includes(text);
    } catch {
      return false;
    }
  });
}
async function waitUntilGone(text) {
  for (let i = 0; i < 50; i += 1) {
    if (processesWith(text).length === 0) return;
    await new Promise(done => setTimeout(done, 100));
  }
  assert.fail(`A process with ${text} is still running`);
}

async function probe(t, more) {
  const server = createServer(socket => socket.end());
  let connections = 0;
  server.on('connection', () => { connections += 1; });
  await new Promise(done => server.listen(0, '127.0.0.1', done));
  t.after(() => server.close());
  const project = join(workspace(t), 'project.kicad_sch');
  writeFileSync(project, 'project data');
  process.env.COPPERLINE_TEST_SECRET = 'do-not-leak';
  t.after(() => { delete process.env.COPPERLINE_TEST_SECRET; });
  const run = await runSandbox(request(t, 'state.mjs',
    [String(server.address().port), project, homedir()], more));
  assert.equal(run.code, 0, run.stderr.toString());
  assert.equal(readFileSync(project, 'utf8'), 'project data');
  return { state: JSON.parse(run.output), connections, project, run };
}

test('no network: neither a host listener nor an outside address', async t => {
  const { state, connections } = await probe(t);
  assert.equal(state.loopbackHost.ok, false);
  assert.equal(state.external.ok, false);
  assert.deepEqual(state.interfaces.value, {});
  assert.equal(connections, 0);
});

test('no write access anywhere', async t => {
  const { state, project } = await probe(t);
  assert.ok(Object.keys(state.writes).includes(project));
  for (const [path, result] of Object.entries(state.writes)) {
    assert.equal(result.ok, false, path);
    assert.ok(['EROFS', 'ENOENT'].includes(result.code), `${path} ${result.code}`);
  }
  assert.equal(state.mkdir.code, 'EROFS');
});

test('no inherited environment, secret, home or agent', async t => {
  const { state, run } = await probe(t);
  assert.deepEqual(state.environment, {});
  assert.ok(!run.output.includes('do-not-leak'));
  for (const [path, result] of Object.entries(state.reads)) {
    assert.equal(result.code, 'ENOENT', path);
  }
});

test('the file system has only the listed inputs', async t => {
  const { state } = await probe(t);
  assert.deepEqual(state.root.value,
    ['app', 'dev', 'input', 'lib', 'lib64', 'old', 'proc', 'usr']);
  assert.deepEqual(state.old.value, []);
  assert.deepEqual(state.dev.value, ['null', 'urandom']);
  assert.deepEqual(state.usrBin.value, ['setpriv', 'umount']);
  assert.equal(state.input.value, 'the design');
});

test('no capability and no way to gain one', async t => {
  const { state } = await probe(t);
  assert.match(state.child.value, /no_new_privs: 1/);
  assert.match(state.child.value, /Capability bounding set: \[none\]/);
  assert.match(state.child.value, /Inheritable capabilities: \[none\]/);
});

test('the default flags also refuse writes and child processes', async t => {
  const { state } = await probe(t, { nodeFlags: undefined });
  assert.equal(state.child.code, 'ERR_ACCESS_DENIED');
  assert.equal(state.writes['/x'].code, 'ERR_ACCESS_DENIED');
});

for (const kind of ['spin', 'sleep']) {
  test(`the time limit stops a program that must ${kind}`, async t => {
    const started = Date.now();
    const more = request(t, 'strain.mjs', [kind], { limits: { wallMs: 1500 } });
    const run = await runSandbox(more);
    assert.equal(run.stopped, 'timeout');
    assert.equal(run.stdout.toString(), 'started\n');
    assert.ok(Date.now() - started < 10_000);
    await waitUntilGone(more.input);
  });
}

test('the processor limit works without the wall clock', async t => {
  const run = await strain(t, 'spin', { cpuSeconds: 1, wallMs: 30_000 });
  assert.equal(run.stopped, null);
  assert.notEqual(run.code, 0);
});

for (const [kind, stream, reason] of [['output', 'output', 'output_limit'],
  ['log', 'stdout', 'log_limit'], ['errors', 'stderr', 'log_limit']]) {
  test(`the size limit stops a flood of ${kind}`, async t => {
    const run = await strain(t, kind,
      { outputBytes: 100_000, logBytes: 100_000 });
    assert.equal(run.stopped, reason);
    assert.equal(run[stream].length, 100_000);
  });
}

for (const kind of ['buffers', 'heap']) {
  test(`the memory limit stops a program that fills ${kind}`, async t => {
    const run = await strain(t, kind, { dataBytes: 512 * 1024 * 1024,
      heapMib: kind === 'heap' ? 4096 : 128 });
    assert.equal(run.stopped, null, 'memory must stop it, not time');
    assert.equal(run.stdout.toString(), 'started\n');
    assert.notEqual(run.code, 0);
  });
}

test('the process limit stops a fork loop', async t => {
  const run = await strain(t, 'processes', { processes: 48 });
  const started = Number(run.output.toString() || 0);
  assert.ok(started >= 1 && started < 8, `${started} children started`);
});

test('the sandbox ends when the adapter is killed', async t => {
  const input = workspace(t);
  const code = `import { runSandbox } from ${
    JSON.stringify(join(adapterRoot, 'lib', 'sandbox.mjs'))};
    await runSandbox(${JSON.stringify({ builder: join(here, 'probes'),
    modules: join(here, 'probes'), input, script: 'strain.mjs',
    arguments: ['sleep'] })});`;
  const adapter = spawn(process.execPath, ['--input-type=module', '-e', code],
    { stdio: 'ignore', env: { ...process.env, TMPDIR: input } });
  const inside = () => processesWith('/app/builder/strain.mjs')
    .filter(pid => pid !== String(adapter.pid));
  for (let i = 0; i < 100 && inside().length < 2; i += 1) {
    await new Promise(done => setTimeout(done, 100));
  }
  assert.ok(inside().length >= 2, 'the sandbox started');
  adapter.kill('SIGKILL');
  await waitUntilGone(input);
});

test('the command is an argument vector and quotes nothing', async t => {
  const input = join(workspace(t), 'a b;$(touch x)\'"');
  mkdirSync(input);
  copyFileSync(designPath('dual-follower.tsx'), join(input, 'design.tsx'));
  const more = request(t, 'strain.mjs', ['file'], { input });
  assert.ok(sandboxArguments('/r', more, defaultLimits).includes(input));
  const run = await runSandbox(more);
  assert.equal(run.code, 0, run.stderr.toString());
});

test('refuse a host without isolation', async t => {
  const refused = host => assert.throws(() => checkHost(host), error => {
    assert.ok(error instanceof IsolationError);
    assert.match(error.message, /The builder did not run/);
    assert.match(error.message, /copperline inspect --circuit-json/);
    return true;
  });
  refused({ platform: 'win32' });
  refused({ platform: 'darwin' });
  refused({ uid: 0 });
  refused({ node: '22.12.0' });
  refused({ node: '20.19.5' });
  refused({ tools: ['/nonexistent/unshare'] });
  assert.doesNotThrow(() => checkHost({ node: '22.13.0' }));
  assert.doesNotThrow(() => checkHost({ node: '24.1.0' }));
});

test('refuse when the kernel or a setup step refuses', async t => {
  // A launcher that fails stands for a kernel that forbids user namespaces.
  await assert.rejects(runSandbox(request(t, 'strain.mjs', ['file'],
    { host: { launcher: '/usr/bin/false' } })), IsolationError);
  await assert.rejects(runSandbox(request(t, 'strain.mjs', ['file'],
    { host: { launcher: '/nonexistent' } })), IsolationError);
  await assert.rejects(runSandbox(request(t, 'strain.mjs', ['file'],
    { node: '/etc' })), IsolationError);
});

test('refuse when the kernel really forbids user namespaces', t => {
  // An outer user namespace with its own limit of zero nested namespaces.
  const work = workspace(t);
  const limit = join(work, 'limit.mjs');
  writeFileSync(limit, `import { writeFileSync } from 'node:fs';
    writeFileSync('/proc/sys/user/max_user_namespaces', '0');`);
  const child = spawnSync('/usr/bin/unshare', ['--user', '--map-user=1000',
    '--map-group=1000', '--keep-caps', '--', process.execPath,
    `--import=${limit}`, join(adapterRoot, 'adapter.mjs'), 'build', '--design',
    designPath('dual-follower.tsx'), '--out', join(work, 'out')],
  { encoding: 'utf8' });
  assert.equal(child.status, 7, child.stderr);
  const { error } = JSON.parse(child.stdout);
  assert.equal(error.reason, 'isolation_unavailable');
  assert.match(error.message, /unshare/);
  assert.deepEqual(readdirSync(work), ['limit.mjs']);
});

test('the command line refuses and writes nothing without isolation', t => {
  const work = workspace(t);
  const out = join(work, 'out');
  const loader = join(work, 'no-linux.mjs');
  writeFileSync(loader,
    "Object.defineProperty(process, 'platform', { value: 'darwin' });");
  const result = runAdapter(['build', '--design',
    designPath('dual-follower.tsx'), '--out', out],
  { ...process.env, NODE_OPTIONS: `--import=${loader}` });
  assert.equal(result.status, 7);
  assert.equal(result.report.error.reason, 'isolation_unavailable');
  assert.match(result.report.error.message, /copperline inspect/);
  assert.deepEqual(readdirSync(work), ['no-linux.mjs']);
});
