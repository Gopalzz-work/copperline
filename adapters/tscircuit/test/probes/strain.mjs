// Exceed one limit of the sandbox. The first argument selects it. Each loop has
// its own end, so that a missing limit gives a failed test and not a full host.
import { spawn } from 'node:child_process';
import { openSync, writeFileSync, writeSync } from 'node:fs';
import { getHeapStatistics } from 'node:v8';

const GIB = 1024 ** 3;
const end = Date.now() + 10_000;
const flood = descriptor => {
  const block = Buffer.alloc(65536, 'x');
  for (let i = 0; i < 1024; i += 1) writeSync(descriptor, block);
};
const actions = {
  spin: () => { while (Date.now() < end); },
  sleep: () => setTimeout(() => {}, 10_000),
  output: () => flood(3),
  log: () => flood(1),
  errors: () => flood(2),
  buffers: () => {
    const kept = [];
    while (kept.length < 64) kept.push(Buffer.alloc(GIB / 64, 1));
  },
  heap: () => {
    const kept = [];
    while (kept.length % 1024 || getHeapStatistics().used_heap_size < GIB) {
      kept.push(new Array(1024).fill(kept.length));
    }
  },
  // Start idle children until the sandbox refuses. Report how many started.
  processes: async () => {
    let started = 0;
    for (let i = 0; i < 200; i += 1) {
      const ok = await new Promise(done => {
        const child = spawn('/app/node',
          ['-e', 'setInterval(() => {}, 1000)'], { stdio: 'ignore' });
        child.on('spawn', () => setTimeout(() =>
          done(child.exitCode === null && child.signalCode === null), 50));
        child.on('error', () => done(false));
      });
      if (!ok) break;
      started += 1;
    }
    writeSync(3, String(started));
    process.exit(0);
  },
  // Open files until the sandbox refuses. Report how many are open.
  files: () => {
    let opened = 0;
    try {
      while (opened < 1000) {
        openSync('/dev/null');
        opened += 1;
      }
    } catch (error) {
      if (error.code !== 'EMFILE') throw error;
    }
    writeSync(3, String(opened));
  },
  file: () => writeFileSync('/dev/null', 'x'),
};
writeSync(1, 'started\n');
await actions[process.argv[2]]();
