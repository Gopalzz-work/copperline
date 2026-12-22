// The isolation itself, tested with programs that try to break it. Most tests
// switch the Node permission model off, so that they prove the kernel boundary.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { chmodSync, copyFileSync, mkdirSync, readFileSync, readdirSync,
  readlinkSync, writeFileSync } from 'node:fs';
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
/** Only the program in the sandbox, not the setup steps before it. */
const programsWith = text => processesWith(text).filter(pid => {
  try {
    return readFileSync(`/proc/${pid}/cmdline`, 'utf8')
      .startsWith('/app/node\0');
  } catch {
    return false;
  }
});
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

test('no descriptor of the caller reaches the program', async t => {
  // The caller is a shell, because Node.js marks its own files close-on-exec.
  const work = workspace(t);
  const secret = join(work, 'secret');
  writeFileSync(secret, 'do-not-leak');
  let received = '';
  const server = createServer(socket => {
    socket.on('data', chunk => { received += chunk; });
    socket.on('error', () => {});
  });
  await new Promise(done => server.listen(0, '127.0.0.1', done));
  t.after(() => server.close());
  const files = [5, 9, 10, 63, 127, 128, 200, 255, 1000];
  const sockets = [6, 62, 201];
  const high = [...files, ...sockets].filter(fd => fd > 60);
  const code = `import { runSandbox } from ${
    JSON.stringify(join(adapterRoot, 'lib', 'sandbox.mjs'))};
    const run = await runSandbox(${JSON.stringify(request(t,
    'descriptors.mjs', high.map(String)))});
    process.stdout.write(run.output);
    process.exitCode = run.code;`;
  const child = spawn('/bin/bash', ['-c', [
    ...files.map(fd => `exec ${fd}<"$1"`),
    ...sockets.map(fd => `exec ${fd}<>"/dev/tcp/127.0.0.1/$2"`),
    'exec "$3" --input-type=module -e "$4"'].join('\n'), 'bash', secret,
  String(server.address().port), process.execPath, code]);
  let [text, errors] = ['', ''];
  child.stdout.on('data', chunk => { text += chunk; });
  child.stderr.on('data', chunk => { errors += chunk; });
  assert.equal(await new Promise(done => child.on('close', done)), 0, errors);
  const seen = JSON.parse(text);
  assert.deepEqual(seen.found, {}, 'no file or socket is open');
  // Node.js itself uses low numbers.
  assert.deepEqual(seen.closed, high.map(String));
  assert.equal(received, '');
});

test('refuse when a descriptor stays open', async t => {
  // A copy of the setup script in which the close step does nothing.
  const work = workspace(t);
  const original = readFileSync(join(adapterRoot, 'lib', 'sandbox-setup.sh'),
    'utf8');
  const changed = original.replace('exec {fd}>&-', ':');
  assert.notEqual(changed, original);
  mkdirSync(join(work, 'lib'));
  for (const name of ['errors.mjs', 'sandbox.mjs', 'sandbox-start.mjs']) {
    copyFileSync(join(adapterRoot, 'lib', name), join(work, 'lib', name));
  }
  writeFileSync(join(work, 'lib', 'sandbox-setup.sh'), changed);
  const code = `import { runSandbox } from ${
    JSON.stringify(join(work, 'lib', 'sandbox.mjs'))};
    await runSandbox(${JSON.stringify(request(t, 'strain.mjs', ['file']))});`;
  // A hosted runner leaves its own descriptors open. The shell closes them, so
  // that only the tested one can stay open. The first shell stands for a runner.
  const run = (redirect, noise) => spawnSync('/bin/bash', ['-c',
    `${noise}exec /bin/bash -c "$1" bash "$2" "$3"`, 'bash',
    `for path in /proc/self/fd/*; do
      fd=\${path##*/}
      if ((fd > 2)); then exec {fd}>&-; fi
    done
    ${redirect}exec "$1" --input-type=module -e "$2"`,
    process.execPath, code], { encoding: 'utf8' });
  for (const noise of ['', 'exec 142</dev/null 145</dev/null; ']) {
    const leaking = run('exec 200</dev/null; ', noise);
    assert.equal(leaking.status, 1);
    assert.match(leaking.stderr, /IsolationError: .*descriptor 200 stays open/);
    const control = run('', noise);
    assert.equal(control.status, 0,
      `the same copy runs without the descriptor: ${control.stderr}`);
  }
});

test('close a descriptor whose target is gone', async t => {
  // The descriptor list of a process that ended is still open, but a test that
  // follows the link says that it does not exist.
  const code = `import { runSandbox } from ${
    JSON.stringify(join(adapterRoot, 'lib', 'sandbox.mjs'))};
    const run = await runSandbox(${JSON.stringify(request(t,
    'descriptors.mjs', ['60']))});
    process.stdout.write(run.output);
    process.exitCode = run.code;`;
  const child = spawnSync('/bin/bash', ['-c', `sleep 60 & exec 60<"/proc/$!/fd"
    kill $!
    wait $! 2>/dev/null
    [[ -L /proc/self/fd/60 ]] || exit 9
    exec "$1" --input-type=module -e "$2"`, 'bash', process.execPath, code],
  { encoding: 'utf8' });
  assert.equal(child.status, 0, child.stderr);
  assert.deepEqual(JSON.parse(child.stdout), { found: {}, closed: ['60'] });
});

test('own namespaces of each kind and an own host name', async t => {
  const mark = `mark-${process.pid}`; // Another test run can be active.
  const running = strain(t, 'sleep', { wallMs: 4000 },
    { arguments: ['sleep', mark] });
  let inside = [];
  for (let i = 0; i < 100 && inside.length === 0; i += 1) {
    await new Promise(done => setTimeout(done, 20));
    inside = programsWith(mark);
  }
  assert.equal(inside.length, 1, 'the program runs');
  for (const kind of ['user', 'mnt', 'net', 'pid', 'ipc', 'uts', 'cgroup']) {
    assert.notEqual(readlinkSync(`/proc/${inside[0]}/ns/${kind}`),
      readlinkSync(`/proc/self/ns/${kind}`), kind);
  }
  assert.equal((await running).stopped, 'timeout');
  const { state } = await probe(t);
  assert.equal(state.hostname, 'sandbox');
});

test('each resource limit is in force and cannot be raised', async t => {
  const { state } = await probe(t);
  const both = value => ({ soft: value, hard: value });
  const { userLimits: have } = state;
  assert.deepEqual(have.cpu_time_seconds, both(defaultLimits.cpuSeconds));
  assert.deepEqual(have.max_user_processes, both(defaultLimits.processes));
  assert.deepEqual(have.open_files, both(defaultLimits.openFiles));
  assert.deepEqual(have.data_seg_size_kbytes ?? have.data_seg_size_bytes,
    both(defaultLimits.dataBytes));
  assert.deepEqual(have.file_size_blocks, both(0));
  assert.deepEqual(have.core_file_size_blocks, both(0));
});

test('the file limit stops a program that opens many files', async t => {
  const run = await strain(t, 'files', { openFiles: 64 });
  const opened = Number(run.output);
  assert.ok(opened > 0 && opened < 64, `${opened} files are open`);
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
    arguments: ['sleep', input] })});`;
  const adapter = spawn(process.execPath, ['--input-type=module', '-e', code],
    { stdio: 'ignore', env: { ...process.env, TMPDIR: input } });
  // Wait for the program itself. An earlier step would end without the parent
  // for another reason, because its status pipe is closed then.
  for (let i = 0; i < 100 && programsWith(input).length === 0; i += 1) {
    await new Promise(done => setTimeout(done, 100));
  }
  assert.equal(programsWith(input).length, 1, 'the program runs');
  await new Promise(done => setTimeout(done, 500));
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

test('refuse when the last step fails, not only an early one', async t => {
  // The file system is complete here. Only the start of Node.js fails.
  const work = workspace(t);
  const notExecutable = join(work, 'node');
  copyFileSync('/usr/bin/true', notExecutable);
  chmodSync(notExecutable, 0o644);
  await assert.rejects(runSandbox(request(t, 'strain.mjs', ['file'],
    { node: notExecutable })), error => error instanceof IsolationError &&
    /setpriv/.test(error.message));
  await assert.rejects(runSandbox(request(t, 'strain.mjs', ['file'],
    { node: '/usr/bin/false' })), IsolationError);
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
