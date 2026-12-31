// Failed writes, killed processes and signals leave no result that looks valid.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import test from 'node:test';
import { adapterRoot, board, readJson, resistor, workspace }
  from './helpers.mjs';

// A write or a rename in the output directory fails, or the process ends, at
// the file with this name. Each other call works.
const fault = `import fs from 'node:fs';
import { syncBuiltinESMExports } from 'node:module';
import { basename, dirname } from 'node:path';
const { FAULT_FILE, FAULT_OUT, FAULT_KIND } = process.env;
const { writeFileSync, renameSync } = fs;
const hit = path => dirname(String(path)) === FAULT_OUT &&
  basename(String(path)).startsWith(FAULT_FILE);
const fail = syscall => {
  if (FAULT_KIND.startsWith('kill')) process.kill(process.pid, 'SIGKILL');
  throw Object.assign(new Error('ENOSPC: no space left on device'),
    { code: 'ENOSPC', syscall });
};
let failed = false;
fs.writeFileSync = (path, data, ...more) => {
  if (failed || !hit(path) || FAULT_KIND.endsWith('rename')) {
    return writeFileSync(path, data, ...more);
  }
  failed = true;
  writeFileSync(path, data.slice(0, data.length / 2), ...more);
  return fail('write');
};
fs.renameSync = (from, to) => {
  if (failed || !hit(to) || !FAULT_KIND.endsWith('rename')) {
    return renameSync(from, to);
  }
  failed = true;
  return fail('rename');
};
syncBuiltinESMExports();
`;
const outputs = ['builder-output.json', 'builder-stdout.log',
  'builder-stderr.log', 'report.json', 'design.circuit.json'];

for (const kind of ['write', 'rename', 'kill', 'kill-rename']) {
  for (const name of outputs) {
    test(`a ${kind} failure at ${name} leaves no result that looks complete`,
      t => {
        const work = workspace(t);
        const [design, out, loader] = ['design.tsx', 'out', 'fault.mjs']
          .map(file => join(work, file));
        writeFileSync(design, board(resistor('R1')));
        writeFileSync(loader, fault);
        const child = spawnSync(process.execPath, [`--import=${loader}`,
          join(adapterRoot, 'adapter.mjs'), 'build', '--design', design,
          '--out', out], { encoding: 'utf8', env: { ...process.env,
          FAULT_FILE: name, FAULT_OUT: out, FAULT_KIND: kind } });
        const files = readdirSync(out);
        assert.ok(!files.includes('design.circuit.json'), files.join());
        if (kind.startsWith('kill')) {
          assert.equal(child.signal, 'SIGKILL');
          assert.ok(!files.includes(name), 'a partial file has a final name');
          // The one state in which a report of success has no design: the kill
          // came between the two last renames.
          const between = kind === 'kill-rename' &&
            name === 'design.circuit.json';
          assert.equal(files.includes('report.json'), between);
          if (between) {
            assert.equal(readJson(join(out, 'report.json')).ok, true);
            assert.ok(files.includes(`${name}.partial`));
          }
          return;
        }
        assert.equal(child.status, 7, child.stdout + child.stderr);
        const report = JSON.parse(child.stdout);
        assert.equal(report.error.reason, 'io_failed');
        assert.deepEqual(files.filter(file => file.endsWith('.partial')), []);
        assert.deepEqual(readJson(join(out, 'report.json')), report);
        assert.deepEqual(files.sort(),
          [...Object.keys(report.files), 'report.json'].sort());
      });
  }
}

for (const [signal, status] of [['SIGINT', 130], ['SIGTERM', 143],
  ['SIGHUP', 129]]) {
  test(`${signal} stops the builder and leaves no temporary directory`,
    async t => {
      const work = workspace(t);
      const temporary = join(work, 'tmp');
      mkdirSync(temporary);
      const design = join(work, 'design.tsx');
      writeFileSync(design, 'console.log("started"); while (true);');
      const child = spawn(process.execPath, [join(adapterRoot, 'adapter.mjs'),
        'build', '--design', design, '--out', join(work, 'out')],
      { env: { ...process.env, TMPDIR: temporary } });
      let text = '';
      child.stdout.on('data', chunk => { text += chunk; });
      const ended = new Promise(done => child.on('close', done));
      for (let i = 0; i < 100; i += 1) {
        if (readdirSync(temporary).length === 2) break;
        await new Promise(done => setTimeout(done, 50));
      }
      assert.equal(readdirSync(temporary).length, 2, 'the builder started');
      await new Promise(done => setTimeout(done, 500));
      const sent = Date.now();
      child.kill(signal);
      assert.equal(await ended, status);
      assert.ok(Date.now() - sent < 10_000, 'the builder ran to its limit');
      assert.equal(JSON.parse(text).error.reason, 'interrupted');
      assert.deepEqual(readdirSync(work).sort(), ['design.tsx', 'tmp']);
      assert.deepEqual(readdirSync(temporary), []);
    });
}
