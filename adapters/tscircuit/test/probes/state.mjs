// Report what a program can see and do in the sandbox.
import { readdirSync, readFileSync, writeFileSync, writeSync, mkdirSync }
  from 'node:fs';
import { hostname, networkInterfaces, userInfo } from 'node:os';
import { connect } from 'node:net';
import { spawnSync } from 'node:child_process';

const attempt = action => {
  try {
    return { ok: true, value: action() };
  } catch (error) {
    return { ok: false, code: error.code ?? error.name };
  }
};
const dial = (host, port) => new Promise(done => {
  const socket = connect({ host, port, timeout: 3000 });
  socket.on('connect', () => done({ ok: true }));
  socket.on('timeout', () => done({ ok: false, code: 'timeout' }));
  socket.on('error', error => done({ ok: false, code: error.code }));
});
const [port, projectFile, home] = process.argv.slice(2);
const writes = {};
for (const path of ['/x', '/tmp/x', '/input/x', '/input/design.tsx',
  '/app/builder/x', '/app/node_modules/x', '/usr/lib/x', '/dev/x',
  projectFile]) {
  writes[path] = attempt(() => writeFileSync(path, 'x'));
}
const result = {
  root: attempt(() => readdirSync('/').sort()),
  usrBin: attempt(() => readdirSync('/usr/bin')),
  dev: attempt(() => readdirSync('/dev').sort()),
  old: attempt(() => readdirSync('/old')),
  hostname: hostname(),
  userLimits: process.report.getReport().userLimits,
  environment: { ...process.env },
  interfaces: attempt(() => networkInterfaces()),
  loopbackHost: await dial('127.0.0.1', Number(port)),
  external: await dial('1.1.1.1', 443),
  name: attempt(() => userInfo()),
  reads: Object.fromEntries([projectFile, home, '/root', '/home', '/etc/passwd',
    '/proc/self/environ', '/tmp', '/run'].map(path => [path, attempt(() => {
    try { return readFileSync(path, 'utf8'); }
    catch (error) {
      if (error.code !== 'EISDIR') throw error;
      return readdirSync(path);
    }
  })])),
  writes,
  mkdir: attempt(() => mkdirSync('/new')),
  child: attempt(() => {
    const child = spawnSync('/usr/bin/setpriv', ['--dump']);
    if (child.error) throw child.error;
    return child.stdout.toString();
  }),
  input: attempt(() => readFileSync('/input/design.tsx', 'utf8')),
};
writeSync(3, JSON.stringify(result));
