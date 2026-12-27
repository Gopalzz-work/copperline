// Reuse the result of an earlier complete run of verify.yml if each input is equal.
// Usage, in the workflow only:
//   node .github/checks/reuse.mjs inputs
//     Remove the files in not-inputs.txt from the checkout. So no check can read them.
//   node .github/checks/reuse.mjs environment
//     Give the output "key": the image and the tools of this job.
//   node .github/checks/reuse.mjs decide
//     Give the output "linux", "macos" or "windows": the number of the earlier run, or
//     nothing. Without the same number from all three systems, all jobs run.
// docs/agents/result-reuse.md has the design, the inputs and the risks.
//
// Each error, and each value that is not known, gives a full run.
import { execFile, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { appendFileSync, existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
import { promisify } from 'node:util';

const workflow = '.github/workflows/verify.yml';
const listFile = '.github/checks/not-inputs.txt';
const requiredJob = 'Copperline required checks';
const systems = { 'ubuntu-24.04': 'linux', 'macos-15': 'macos', 'windows-2025': 'windows' };
// Some inputs have no version, such as the servers that the tests use. So a result
// is not used for a long time.
export const maximumAge = 3 * 24 * 3600 * 1000;
const maximumRuns = 8;
// A document is short, and each changed one needs a request to GitHub.
const maximumDocuments = 50;
const maximumLength = 1024 * 1024;

const sha256 = text => createHash('sha256').update(text).digest('hex');

function run(command, args, options = {}) {
  const child = spawnSync(command, args,
    { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024, timeout: 120_000, ...options });
  if (child.error || child.status !== 0) {
    throw new Error(`${command} ${args.slice(0, 4).join(' ')}: ${child.error || child.stderr}`);
  }
  return child.stdout;
}

// The same, but other work continues.
const start = async (command, args, options = {}) => (await promisify(execFile)(command, args,
  { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024, timeout: 120_000, ...options })).stdout;

// --- Files -------------------------------------------------------------------

// A line is a file, or a directory with "/" at the end. No other pattern is possible.
export function readList(text) {
  const entries = text.split(/\r?\n/).map(line => line.trim())
    .filter(line => line && !line.startsWith('#'));
  for (const entry of entries) {
    if (!/^[A-Za-z0-9_.-]+(\/[A-Za-z0-9_.-]+)*\/?$/.test(entry) || entry.includes('..')
        || /^\.github(\/|$)/.test(entry)) {
      throw new Error(`not-inputs.txt has an entry that is not permitted: ${entry}`);
    }
  }
  if (entries.length === 0) throw new Error('not-inputs.txt has no entry');
  return entries;
}

const isInput = (path, list) =>
  !list.some(entry => entry.endsWith('/') ? path.startsWith(entry) : path === entry);

// Two names with an equal result can be one name on Windows or macOS. The capital letters
// at the end find two small letters with one capital letter.
const sameName = name => name.normalize('NFC').toLowerCase().toUpperCase();

// Windows and macOS give two names that differ only in capital letters one file. macOS does
// the same with the Unicode forms of a letter. A list of the files shows such names, for
// example in unit_script_policy and in git status, but not the files that are not in the
// checkout. So this compares all names of the commit, also the name of each directory.
function refuseEqualNames(paths) {
  const names = new Map();
  for (const path of paths) {
    const parts = path.split('/');
    for (let count = 1; count <= parts.length; count += 1) {
      const name = parts.slice(0, count).join('/');
      const key = sameName(name);
      const other = names.get(key) ?? name;
      if (other !== name) {
        throw new Error(`two names differ only in capital letters or Unicode form: ${other} ${name}`);
      }
      names.set(key, name);
    }
  }
}

// The mode, the type and the hash of each path.
const readTree = (git, commit) => new Map(git(['ls-tree', '-r', '-z', '--full-tree', commit]).split('\0')
  .filter(Boolean).map(line => {
    const tab = line.indexOf('\t');
    return [line.slice(tab + 1), line.slice(0, tab)];
  }));

// With these attributes, plain text always gives a clean checkout. With "ident", an encoding
// or a filter, this depends on the text. A line that has another form, such as a macro or
// a pattern in quotation marks, is not permitted.
const attributeLine = /^[ \t]*([\w.*?/-]+([ \t]+(-?text|eol=lf|whitespace=[a-z0-9=,-]+))+[ \t]*|#.*)?$/;
const attributeNames = ['text', 'eol', 'whitespace', 'diff'];

function attributesFault(git, files, commit, changed) {
  for (const [path, entry] of files) {
    if (!/(^|\/)\.GITATTRIBUTES$/.test(sameName(path))) continue;
    if (!entry.startsWith('100644 blob ')) return `special attributes: ${path}`;
    const other = git(['cat-file', 'blob', entry.split(' ')[2]]).split('\n')
      .find(line => !attributeLine.test(line));
    if (other !== undefined) return `attributes that are not permitted: ${path}: ${other}`;
  }
  if (changed.length === 0) return '';
  // Git also reads attributes from the settings of the computer. They come with the image.
  const values = git(['check-attr', '-a', '-z', `--source=${commit}`, '--', ...changed]).split('\0');
  const name = values.find((value, index) => index % 3 === 1 && !attributeNames.includes(value));
  return name === undefined ? '' : `the settings of Git have the attribute ${name}`;
}

// A reason why the checks can give another result for "files" than for the files of the
// earlier commit, or nothing. Only one difference is permitted: new text in a document
// that the earlier commit has too. So each name, mode, link and attribute was in a run
// that is green. With the permitted attributes, a text without CR gives a clean checkout
// on each system.
export function treeFault(git, files, earlier, commit) {
  // The list is an input. So two trees without a fault have the same list.
  const list = readList(git(['cat-file', 'blob', `${commit}:${listFile}`]));
  const changed = [...new Set([...files.keys(), ...earlier.keys()])]
    .filter(path => files.get(path) !== earlier.get(path));
  for (const path of changed) {
    if (isInput(path, list)) return `other input: ${path}`;
    if (![files, earlier].every(tree => /^100644 blob /.test(tree.get(path) ?? ''))) {
      return `new, deleted or special document: ${path}`;
    }
    if (/(^|\/)\.GIT[^/]*$/.test(sameName(path))) return `other rules for Git: ${path}`;
  }
  if (changed.length > maximumDocuments) return `${changed.length} changed documents`;
  const attributes = attributesFault(git, files, commit, changed);
  if (attributes) return attributes;
  for (const path of changed) {
    const text = git(['cat-file', 'blob', files.get(path).split(' ')[2]]);
    // Bytes that are not UTF-8 become U+FFFD.
    if (Buffer.byteLength(text) > maximumLength || /[\r\0\ufffd]/.test(text)) return `not a plain text: ${path}`;
  }
  return '';
}

function requireClean(git) {
  const changed = git(['status', '--porcelain=v1', '--untracked-files=no']);
  if (changed) throw new Error(`the checkout is not clean: ${changed}`);
}

// The removal must not hide a fault of the checkout, for example line ends that
// .gitattributes does not permit, or two names that Windows gives one file. So this
// examines the complete checkout first. After "read-tree", git status compares the
// content of each file, and not only its time and size.
export function removeOtherFiles(git, list, exists = existsSync) {
  refuseEqualNames(git(['ls-tree', '-r', '-z', '--name-only', '--full-tree', 'HEAD']).split('\0').filter(Boolean));
  git(['read-tree', 'HEAD']);
  requireClean(git);
  git(['sparse-checkout', 'set', '--no-cone', '/*', ...list.map(entry => `!/${entry}`)]);
  const left = list.filter(entry => exists(entry));
  if (left.length > 0) throw new Error(`these files are still in the checkout: ${left.join(' ')}`);
  requireClean(git);
}

// --- Image and tools ---------------------------------------------------------

// The packages that the jobs install, and the dependencies of KiCad, which does not
// come from Ubuntu. A package that is not found from here gives an
// unknown environment, so this list cannot be too short without a full run.
const roots = ('ninja-build jq libjq-dev openssh-client clang libclang-rt-dev clang-tidy cppcheck '
  + 'ngspice llvm afl++ ccache curl cmake build-essential libexpat1-dev liblapack-dev zip unzip '
  + 'libc6 libcairo2 libcurl4t64 libfontconfig1 libfreetype6 libgcc-s1 libgit2-1.7 '
  + 'libglib2.0-0t64 libglu1-mesa libglx0 libgtk-3-0t64 libharfbuzz0b libnng1 '
  + 'libocct-data-exchange-7.6t64 libocct-foundation-7.6t64 libocct-modeling-algorithms-7.6t64 '
  + 'libocct-modeling-data-7.6t64 libocct-ocaf-7.6t64 libodbc2 libpoppler-glib8t64 '
  + 'libprotobuf32t64 libpython3.12t64 libsecret-1-0 libspnav0 libstdc++6 libwayland-client0 '
  + 'libwxbase3.2-1t64 libwxgtk-gl3.2-1t64 libwxgtk-webview3.2-1t64 libwxgtk3.2-1t64 libzstd1 '
  + 'zlib1g libngspice0 python3-wxgtk4.0').split(' ');
const modelicaServer = 'https://build.openmodelica.org/apt/dists/noble/stable/binary-amd64/Packages';
const modelicaList = '/var/lib/apt/lists/build.openmodelica.org_apt_dists_noble_stable_binary-amd64_Packages';

// "Package: x", "Version: y" lines of apt-cache as a map.
export function packageVersions(text) {
  const versions = new Map();
  let name = '';
  for (const line of text.split('\n')) {
    if (line.startsWith('Package: ')) name = line.slice(9).trim();
    else if (line.startsWith('Version: ')) versions.set(name, line.slice(9).trim());
  }
  return versions;
}

// The packages of Ubuntu that "omc" needs. Its package list names them, so a job and
// the decision find the same names.
export function neededPackages(text, root = 'omc') {
  const needs = new Map();
  let name = '';
  for (const line of text.split('\n')) {
    if (line.startsWith('Package: ')) {
      name = line.slice(9).trim();
      if (!needs.has(name)) needs.set(name, []);
    } else if (/^(Pre-)?Depends: /.test(line)) {
      needs.get(name).push(...line.slice(line.indexOf(':') + 1).split(/[,|]/)
        .map(part => part.trim().split(/[ (:]/)[0]));
    }
  }
  if (!needs.has(root)) throw new Error(`the package list has no ${root}`);
  const found = new Set([root]);
  // A Set also gives the entries that the loop adds.
  for (const entry of found) for (const need of needs.get(entry) ?? []) found.add(need);
  const other = [...found].filter(entry => entry && !needs.has(entry)).sort();
  if (!other.every(entry => /^[a-z0-9][a-z0-9.+-]*$/.test(entry))) throw new Error('a wrong package name');
  return other;
}

// The version and the hash of these packages and of all packages that they need.
async function described(names) {
  const all = [...new Set((await start('apt-cache', ['depends', '--recurse', '--no-suggests',
    '--no-conflicts', '--no-breaks', '--no-replaces', '--no-enhances', ...names]))
    .split('\n').filter(line => /^[a-z0-9]/.test(line)))].sort();
  return (await start('apt-cache', ['show', '--no-all-versions', ...all])).split('\n')
    .filter(line => /^(Package|Version|SHA256): /.test(line)).join('\n');
}

// Each package that this job installed must have the version that the key describes.
// kicad-linux.sh and kicad-earlier.sh compare the KiCad packages with a SHA256.
export function unknownPackages(before, now, versions, modelica) {
  const old = new Set(before.split('\n'));
  return now.split('\n').filter(line => line && !old.has(line)).filter(line => {
    const [name, version] = line.split(' ');
    return versions.get(name) !== version && !/^kicad(-|$)/.test(name)
      && !(modelica.get(name) === version);
  });
}

async function linux(record, environment) {
  const before = `${environment.RUNNER_TEMP}/copperline-packages-before`;
  // A job that installed nothing uses only the image.
  if (record && !existsSync(before)) return {};
  let modelica = '';
  if (!record) {
    const lists = start('bash', ['-c', 'source .github/checks/packages.sh && cp_lists 60']);
    const answer = await fetch(modelicaServer, { signal: AbortSignal.timeout(10_000) })
      .catch(() => ({ ok: false }));
    if (answer.ok) modelica = await answer.text();
    await lists;
  } else if (existsSync('/etc/apt/sources.list.d/openmodelica.list')) {
    modelica = readFileSync(modelicaList, 'utf8');
  }
  const [text, needed] = await Promise.all([described(roots),
    modelica ? described(neededPackages(modelica)) : '']);
  const parts = { apt: sha256(text) };
  if (modelica) parts.modelica = sha256(`${modelica.trim()}\n${needed}`);
  if (record) {
    const unknown = unknownPackages(readFileSync(before, 'utf8'),
      run('dpkg-query', ['-W', '-f', '${Package} ${Version}\\n']),
      packageVersions(`${text}\n${needed}`), packageVersions(modelica));
    if (unknown.length > 0) throw new Error(`packages without a known version: ${unknown.join(', ')}`);
  }
  return parts;
}

// Not each job on macOS installs ccache. So each tool has its own value: the versions of
// the tool and of all that it needs. "needs" has lines such as "jq: oniguruma".
export function brewTools(needs, installed) {
  const versions = new Map(installed.split('\n').filter(Boolean).map(line => [line.split(' ')[0], line.trim()]));
  const parts = {};
  for (const line of needs.split('\n').filter(Boolean)) {
    const [tool, others = ''] = line.split(':');
    if (!versions.has(tool)) continue;
    const names = [tool, ...others.split(' ').filter(Boolean)];
    const missing = names.filter(name => !versions.has(name));
    if (missing.length > 0) throw new Error(`brew does not have ${missing.join(' ')}`);
    parts[tool] = sha256(names.map(name => versions.get(name)).sort().join('\n'));
  }
  if (!parts.jq || !parts.ninja) throw new Error(`brew: ${needs}`);
  return parts;
}

async function macos(record) {
  const tools = ['jq', 'ninja', 'ccache'];
  if (!record) await start('brew', ['install', ...tools]);
  const [needs, installed] = await Promise.all([start('brew', ['deps', '--for-each', ...tools]),
    start('brew', ['list', '--formula', '--versions'])]);
  return brewTools(needs, installed);
}

const wantedPackage = 'mingw-w64-ucrt-x86_64-jq';
// The packages after an upgrade and the installation of jq, as "pacman -Q" gives them.
export function upgradedPackages(installed, ...changes) {
  const versions = new Map();
  for (const line of [installed, ...changes].join('\n').split(/\r?\n/)) {
    const [name, version] = line.trim().split(' ');
    if (version) versions.set(name, version);
  }
  if (!versions.has(wantedPackage)) throw new Error('pacman does not know jq');
  return sha256([...versions].map(pair => pair.join(' ')).sort().join('\n'));
}

const msys = 'C:\\msys64';
// A job that did not change the MSYS2 packages of the image uses only the image. "jq" is
// not in the image, so each job that ran the step for it has it.
export function changedPackages(directory, startTime) {
  return statSync(directory).ctimeMs >= startTime
    || readdirSync(directory).some(name => name.startsWith(`${wantedPackage}-`));
}

async function windows(record, environment) {
  if (record && !changedPackages(`${msys}\\var\\lib\\pacman\\local`,
    statSync(environment.GITHUB_EVENT_PATH).ctimeMs)) return {};
  // One shell without the files of a login is faster.
  const shell = command => start(`${msys}\\usr\\bin\\bash.exe`, ['-c', `export PATH=/usr/bin; ${command}`],
    { env: { ...process.env, MSYSTEM: 'UCRT64' } });
  if (record) return { msys2: upgradedPackages(await shell('pacman -Q')) };
  const format = "--print --print-format '%n %v'";
  return { msys2: upgradedPackages(await shell(`pacman -Sy > /dev/null && pacman -Q && `
    + `pacman -Su ${format} && pacman -S --needed ${format} ${wantedPackage}`)) };
}

// For example "image=ubuntu24/20261215.1 apt=<hash>".
export async function environmentKey(record, environment = process.env) {
  const system = { Linux: linux, macOS: macos, Windows: windows }[environment.RUNNER_OS];
  if (!system || !environment.ImageOS || !environment.ImageVersion) throw new Error('unknown image');
  const parts = { image: `${environment.ImageOS}/${environment.ImageVersion}`,
    ...await system(record, environment) };
  return Object.entries(parts).map(pair => pair.join('=')).join(' ');
}

// A job can use fewer tools than the decision knows, but never one that is not equal.
export function sameEnvironment(recorded, current) {
  const known = new Set(current.split(' '));
  const parts = recorded.split(' ');
  return parts.every(part => /^[a-z0-9]+=[A-Za-z0-9._/-]+$/.test(part) && known.has(part))
    && parts.filter(part => part.startsWith('image=')).length === 1;
}

// --- Decision ----------------------------------------------------------------

// main, integration branches, releases, tags, merge groups and each second attempt do
// a complete run. The workflow has the same rule.
export function alwaysComplete(event) {
  return event.attempt !== '1' || !['push', 'pull_request', 'workflow_dispatch'].includes(event.name)
    || !/^refs\/(heads|pull)\//.test(event.ref)
    || /^refs\/heads\/(main|integration|release)([-/]|$)/.test(event.ref);
}

// A reason why the jobs of an earlier run are no proof, or nothing.
export function jobsFault(jobs, label, current) {
  let own = 0;
  if (!jobs.some(job => job.name === requiredJob)) return 'the last job is missing';
  for (const job of jobs) {
    if (/^reuse( |$)/.test(job.name)) continue;
    if (job.status !== 'completed' || job.conclusion !== 'success') {
      return `${job.name}: ${job.conclusion}`;
    }
    if (job.name === requiredJob) continue;
    const system = (job.labels || []).length === 1 ? systems[job.labels[0]] : undefined;
    if (!system) return `${job.name}: unknown runner ${job.labels}`;
    const records = (job.steps || []).filter(step => step.name.startsWith('Environment '));
    if (records.length !== 1 || records[0].conclusion !== 'success') {
      return `${job.name}: no environment`;
    }
    if (job.labels[0] !== label) continue;
    own += 1;
    if (!sameEnvironment(records[0].name.slice('Environment '.length), current)) {
      return `${job.name}: other environment: ${records[0].name}`;
    }
  }
  return own > 0 ? '' : `no job on ${label}`;
}

// Return the number of a run that is a proof for this event, or undefined.
export async function decide({ event, git, api, environment, now = Date.now(), log = () => {} }) {
  if (alwaysComplete(event)) return log('this event always does a complete run');
  const fetchCommit = commit => {
    if (!/^[0-9a-f]{40}$/.test(commit)) throw new Error(`not a commit: ${commit}`);
    git(['fetch', '--quiet', '--no-tags', '--depth=1', '--filter=blob:none', 'origin', commit]);
    return readTree(git, commit);
  };
  // For a pull request, "portable" uses the merge commit, the other jobs use the head,
  // and "performance" also uses the base.
  // The tools need the most time, so look for them at the same time.
  const tools = environment();
  tools.catch(() => {});
  const trees = event.commits.map(fetchCommit);
  const since = new Date(now - maximumAge).toISOString().slice(0, 19) + 'Z';
  const { workflow_runs: runs } = await api(
    `actions/workflows/verify.yml/runs?status=success&per_page=50&created=${encodeURIComponent('>=' + since)}`);
  const possible = runs.filter(run => run.status === 'completed' && run.conclusion === 'success'
    && String(run.id) !== event.run
    && ['push', 'workflow_dispatch'].includes(run.event)
    && run.path === workflow
    && run.head_repository?.full_name === event.repository
    && now - Date.parse(run.created_at) < maximumAge).slice(0, maximumRuns);
  log(`${possible.length} earlier runs are possible`);
  let current;
  for (const run of possible) {
    let reason;
    try {
      const earlier = fetchCommit(run.head_sha);
      for (const files of trees) reason ||= treeFault(git, files, earlier, run.head_sha);
      if (!reason) {
        const { jobs, total_count: total } = await api(`actions/runs/${run.id}/jobs?filter=latest&per_page=100`);
        current ??= await tools;
        reason = total === jobs.length ? jobsFault(jobs, event.label, current) : 'too many jobs';
      }
    } catch (error) {
      reason = `error: ${error.message}`;
    }
    log(`run ${run.id} at ${run.head_sha}: ${reason || 'no check can have another result'}`);
    if (!reason) return String(run.id);
  }
  return undefined;
}

async function main(mode) {
  const git = args => run('git', args);
  const env = process.env;
  const output = (name, value) => appendFileSync(env.GITHUB_OUTPUT, `${name}=${value}\n`);
  if (mode === 'inputs') {
    removeOtherFiles(git, readList(readFileSync(listFile, 'utf8')));
    return;
  }
  if (mode === 'environment') {
    // The job did its checks. Without a key, a later run cannot use its result.
    const key = await environmentKey(true).catch(error => {
      console.log(`::notice::The environment is not known: ${error.message}`);
      return 'unknown';
    });
    console.log(key);
    output('key', key);
    return;
  }
  if (mode !== 'decide') throw new Error('usage: reuse.mjs inputs|environment|decide');
  const payload = JSON.parse(readFileSync(env.GITHUB_EVENT_PATH, 'utf8'));
  const pull = payload.pull_request;
  const event = { name: env.GITHUB_EVENT_NAME, ref: env.GITHUB_REF, attempt: env.GITHUB_RUN_ATTEMPT,
    run: env.GITHUB_RUN_ID, repository: env.GITHUB_REPOSITORY, label: env.RUNNER_LABEL,
    commits: [...new Set([env.GITHUB_SHA, ...pull ? [pull.head.sha, pull.base.sha] : []])] };
  const api = async path => {
    const answer = await fetch(`${env.GITHUB_API_URL}/repos/${event.repository}/${path}`,
      { signal: AbortSignal.timeout(15_000), headers: { Accept: 'application/vnd.github+json',
        Authorization: `Bearer ${env.GH_TOKEN}`, 'X-GitHub-Api-Version': '2022-11-28' } });
    if (!answer.ok) throw new Error(`${path}: ${answer.status}`);
    return answer.json();
  };
  const log = text => console.log(text);
  const found = await decide({ event, git, api, log,
    environment: () => environmentKey(false) }).catch(error => log(`error: ${error.message}`));
  if (!found) {
    console.log('All jobs run.');
    // Do not wait for the versions of the tools.
    process.exit(0);
  }
  output(systems[event.label], found);
  const url = `${env.GITHUB_SERVER_URL}/${event.repository}/actions/runs/${found}`;
  appendFileSync(env.GITHUB_STEP_SUMMARY,
    `${event.label}: each input is equal to the inputs of [run ${found}](${url}).\n`);
  console.log(`::notice::Each input is equal to the inputs of ${url}`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  await main(process.argv[2]);
}
