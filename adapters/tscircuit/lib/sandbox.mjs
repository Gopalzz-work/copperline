// Run one JavaScript file in an isolated process. Linux only. Fail closed.
//
// The host side uses util-linux programs with argument vectors. No command
// text is ever built. The program gets an empty environment, no network, a
// read-only file system with only the listed inputs, and resource limits.
import { spawn } from 'node:child_process';
import { accessSync, constants, mkdtempSync, realpathSync, rmdirSync }
  from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const MIB = 1024 * 1024;

export const defaultLimits = Object.freeze({
  wallMs: 120_000,        // Time from start to exit.
  cpuSeconds: 120,        // Processor time per process.
  dataBytes: 2048 * MIB,  // Private writable memory per process.
  heapMib: 1024,          // V8 old generation.
  processes: 48,          // Processes and threads in the sandbox.
  openFiles: 128,
  outputBytes: 16 * MIB,  // Circuit JSON on file descriptor 3.
  logBytes: 1 * MIB,      // Each of standard output and standard error.
});

export const requiredTools = Object.freeze([
  '/usr/bin/unshare', '/usr/bin/setpriv', '/usr/bin/prlimit', '/usr/bin/mount',
  '/usr/bin/umount', '/usr/bin/hostname', '/usr/sbin/pivot_root', '/bin/bash',
]);

const fallback = 'Use prebuilt Circuit JSON instead: ' +
  'copperline inspect --circuit-json <file>.';

export class IsolationError extends Error {
  constructor(detail) {
    super(`Isolation is unavailable: ${detail} The builder did not run. ` +
      fallback);
    this.name = 'IsolationError';
  }
}

export function checkHost(host = {}) {
  const platform = host.platform ?? process.platform;
  const uid = host.uid ?? process.getuid?.();
  const tools = host.tools ?? requiredTools;
  const [major, minor] = (host.node ?? process.versions.node).split('.')
    .map(Number);
  if (platform !== 'linux') {
    throw new IsolationError(`${platform} is not supported. Only Linux is.`);
  }
  if (uid === 0) {
    throw new IsolationError('The adapter does not run as root, because Linux ' +
      'does not apply the process limit to root. Use a normal user.');
  }
  if (major < 22 || major === 23 || (major === 22 && minor < 13)) {
    throw new IsolationError('Node.js 22.13 or later in version 22, or 24 or ' +
      'later, is necessary for the permission model.');
  }
  for (const tool of tools) {
    try {
      accessSync(tool, constants.X_OK);
    } catch {
      throw new IsolationError(`${tool} is missing.`);
    }
  }
}

/** The argument vector for one run. Exported so that a test can inspect it. */
export function sandboxArguments(root, request, limits) {
  return [
    '--pdeathsig', 'KILL', '--',
    '/usr/bin/unshare', '--user', '--map-root-user', '--mount', '--net',
    '--pid', '--ipc', '--uts', '--cgroup', '--fork', '--kill-child=KILL', '--',
    '/usr/bin/prlimit', `--cpu=${limits.cpuSeconds}`,
    `--data=${limits.dataBytes}`, `--nproc=${limits.processes}`,
    `--nofile=${limits.openFiles}`, '--fsize=0', '--core=0', '--',
    '/bin/bash', join(here, 'sandbox-setup.sh'), root,
    realpathSync(request.node ?? process.execPath),
    realpathSync(request.builder), realpathSync(request.modules),
    realpathSync(request.input),
    `--max-old-space-size=${limits.heapMib}`,
    ...(request.nodeFlags ?? ['--permission', '--allow-fs-read=*']),
    '--import=/app/start.mjs', `/app/builder/${request.script}`, ...(request.arguments ?? []),
  ];
}

/**
 * Run request.script from request.builder. Resolve with the exact bytes that
 * the program wrote. stopped is null, 'timeout', 'output_limit', 'log_limit'
 * or 'interrupted', which request.signal (an AbortSignal) causes.
 * Reject with IsolationError if the sandbox did not start.
 */
export async function runSandbox(request) {
  checkHost(request.host);
  const limits = { ...defaultLimits, ...request.limits };
  const root = mkdtempSync(join(tmpdir(), 'copperline-sandbox-'));
  try {
    return await launch(sandboxArguments(root, request, limits), limits,
      request.host?.launcher ?? '/usr/bin/setpriv', request.signal);
  } finally {
    rmdirSync(root);
  }
}

function launch(argv, limits, launcher, signal) {
  return new Promise((resolve, reject) => {
    const child = spawn(launcher, argv, {
      cwd: '/', env: {}, shell: false, detached: true,
      stdio: ['ignore', 'pipe', 'pipe', 'pipe', 'pipe'],
    });
    let stopped = null;
    const stop = reason => {
      stopped ??= reason;
      try {
        process.kill(-child.pid, 'SIGKILL');
      } catch (error) {
        if (error.code !== 'ESRCH') throw error;
      }
    };
    const collect = (stream, limit, reason) => {
      const sink = { chunks: [], size: 0 };
      stream.on('data', chunk => {
        const room = limit - sink.size;
        if (room > 0) sink.chunks.push(chunk.subarray(0, room));
        sink.size += Math.min(chunk.length, Math.max(room, 0));
        if (chunk.length > room) stop(reason);
      });
      return sink;
    };
    const stdout = collect(child.stdout, limits.logBytes, 'log_limit');
    const stderr = collect(child.stderr, limits.logBytes, 'log_limit');
    const output = collect(child.stdio[3], limits.outputBytes, 'output_limit');
    const ready = collect(child.stdio[4], 16, 'log_limit');
    const timer = setTimeout(stop, limits.wallMs, 'timeout');
    const interrupt = () => stop('interrupted');
    signal?.addEventListener('abort', interrupt);
    const settle = () => {
      clearTimeout(timer);
      signal?.removeEventListener('abort', interrupt);
    };
    child.on('error', error => {
      settle();
      reject(new IsolationError(`${launcher} did not start (${error.code}).`));
    });
    child.on('close', (code, killer) => {
      settle();
      const bytes = sink => Buffer.concat(sink.chunks);
      if (bytes(ready).toString() !== 'ready\n') {
        const detail = bytes(stderr).toString().trim().split('\n').at(-1);
        reject(new IsolationError(
          `The sandbox setup failed (${detail || stopped || killer || code}).`));
        return;
      }
      resolve({ code, signal: killer, stopped, output: bytes(output),
        stdout: bytes(stdout), stderr: bytes(stderr) });
    });
  });
}
