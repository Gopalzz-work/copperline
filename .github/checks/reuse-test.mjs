// Property test of reuse.mjs. A run is a proof only if each input is equal. The test
// makes a repository and one earlier complete run. Then it changes one input of each
// kind, one after the other, and requires a complete run each time.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { appendFileSync, chmodSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, renameSync,
  rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { alwaysComplete, brewTools, changedPackages, decide, maximumAge, neededPackages,
  packageVersions, readList, removeOtherFiles, sameEnvironment, unknownPackages, upgradedPackages } from './reuse.mjs';

const checks = dirname(fileURLToPath(import.meta.url));
const root = mkdtempSync(join(tmpdir(), 'copperline-reuse-'));
process.on('exit', () => rmSync(root, { recursive: true, force: true }));
const work = join(root, 'work');
const clone = join(root, 'clone');
function git(directory, ...args) {
  const child = spawnSync('git', ['-C', directory, '-c', 'user.name=Copperline Property',
    '-c', 'user.email=copperline-property@example.invalid', '-c', 'commit.gpgsign=false',
    '-c', 'core.autocrlf=false', ...args], { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024 });
  if (child.status !== 0) throw new Error(`git ${args.join(' ')}: ${child.stderr}`);
  return child.stdout;
}
const put = (path, text) => {
  mkdirSync(dirname(join(work, path)), { recursive: true });
  writeFileSync(join(work, path), text);
};
const commit = () => {
  git(work, 'add', '-A');
  git(work, 'commit', '-q', '--allow-empty', '-m', 'change');
  return git(work, 'rev-parse', 'HEAD').trim();
};
let passed = 0;
const pass = text => { passed += 1; console.log(`PASS reuse: ${text}`); };

// The real list, and one file of each kind.
const list = readFileSync(join(checks, 'not-inputs.txt'), 'utf8');
mkdirSync(work);
git(root, 'init', '-q', work);
git(work, 'config', 'uploadpack.allowAnySHA1InWant', 'true');
git(work, 'config', 'uploadpack.allowFilter', 'true');
for (const [path, text] of Object.entries({
  '.github/workflows/verify.yml': 'gcc\n', '.github/checks/not-inputs.txt': list,
  '.github/checks/verify.sh': 'check\n', 'engine/src/main.c': 'source\n',
  'engine/tests/case.cmake': 'test\n', 'engine/coverage-baseline.json': '{}\n',
  'fixtures/board.kicad_pcb': 'data\n', 'adapters/tscircuit/package-lock.json': '{}\n',
  'CMakeLists.txt': 'build\n', '.clang-tidy': 'rules\n', 'LICENSE': 'text\n',
  'docs/agent-guide.md': 'the program has this text\n', 'docs/HANDOFF.md': 'state\n',
  'docs/adr/0001-c11-engine.md': 'decision\n', 'docs/adr/.gitattributes': '*.txt text\n',
  '.gitattributes': '*.yaml text eol=lf\n', 'cubic.yaml': 'review: true\n',
  'CHANGELOG.md': 'changes\n' })) put(path, text);
const many = Array.from({ length: 51 }, (_, count) => `docs/history/${count}.md`);
for (const path of many) put(path, 'old\n');
const base = commit();
git(root, 'init', '-q', clone);
git(clone, 'remote', 'add', 'origin', `file://${work.replaceAll('\\', '/')}`);

// --- One earlier run ---------------------------------------------------------
const now = Date.parse('2026-12-26T12:00:00Z');
const repository = 'owner/copperline';
const current = { 'ubuntu-24.04': 'image=ubuntu24/1 apt=aa modelica=bb',
  'macos-15': 'image=macos15/1 jq=cc ninja=ce ccache=cf', 'windows-2025': 'image=win25/1 msys2=dd' };
const job = (name, label, key) => ({ name, status: 'completed', conclusion: 'success', labels: [label],
  steps: [{ name: 'Run checks', conclusion: 'success' },
    ...key ? [{ name: `Environment ${key}`, conclusion: 'success' }] : []] });
const makeRun = () => ({
  run: { id: 7, status: 'completed', conclusion: 'success', event: 'workflow_dispatch', head_sha: base,
    path: '.github/workflows/verify.yml', head_repository: { full_name: repository },
    created_at: '2026-12-26T10:00:00Z' },
  jobs: [job('reuse (ubuntu-24.04)', 'ubuntu-24.04'),
    job('engine (gcc)', 'ubuntu-24.04', 'image=ubuntu24/1 apt=aa'),
    job('simulate', 'ubuntu-24.04', current['ubuntu-24.04']),
    job('production', 'ubuntu-24.04', 'image=ubuntu24/1'),
    job('engine (macos)', 'macos-15', current['macos-15']),
    job('windows (Release)', 'windows-2025', current['windows-2025']),
    job('Copperline required checks', 'ubuntu-24.04')],
});
// The files of a commit do not change, so ask git one time for each question.
const answers = new Map();
function cachedGit(args) {
  const question = args.join(' ');
  if (!answers.has(question)) answers.set(question, git(clone, ...args));
  return answers.get(question);
}
async function look(commits, change = () => {}) {
  const earlier = makeRun();
  const event = { name: 'workflow_dispatch', ref: 'refs/heads/topic', attempt: '1', run: '9',
    repository, label: 'ubuntu-24.04', commits };
  const setup = { event, environment: { ...current }, ...earlier, now, total: undefined, error: '' };
  change(setup);
  const lines = [];
  const found = await decide({ event, now: setup.now, log: text => { lines.push(text); },
    git: cachedGit, environment: async () => {
      if (setup.noTools) throw new Error('no tools');
      return setup.environment[event.label];
    },
    api: async path => {
      if (setup.error && path.includes(setup.error)) throw new Error('no answer');
      if (path.startsWith('actions/workflows/')) return { workflow_runs: [setup.run] };
      return { jobs: setup.jobs, total_count: setup.total ?? setup.jobs.length };
    } });
  return { found, text: lines.join('\n') };
}
// All systems must find the run. A change must stop at least one of them.
// "reason" is the text that a complete run must give, so a test does not pass for another reason.
async function check(label, commits, expected, change, reason = /(?:)/) {
  const found = [];
  let text = '';
  for (const system of Object.keys(current)) {
    const result = await look(commits, setup => {
      setup.event.label = system;
      change?.(setup);
    }).catch(error => ({ text: error.message }));
    found.push(result.found);
    text += result.text;
  }
  const reuse = found.every(value => value === '7');
  assert.equal(reuse, expected, `${label}: ${found}: ${text}`);
  assert.match(text, reason, label);
  pass(`${label}: ${expected ? 'the result is used' : 'complete run'}`);
}

await check('the same commit', [base], true);

// --- Files -------------------------------------------------------------------
async function changed(label, expected, change) {
  git(work, 'reset', '-q', '--hard', base);
  change();
  const next = commit();
  assert.notEqual(next, base);
  await check(label, [next], expected);
  return next;
}
const edit = path => () => appendFileSync(join(work, path), 'more\n');
const documents = await changed('a file that is no input', true, edit('docs/HANDOFF.md'));
await changed('a file in a directory that is no input', true, edit('docs/adr/0001-c11-engine.md'));
await changed('new text in three documents', true, () => {
  for (const path of ['CHANGELOG.md', 'cubic.yaml']) edit(path)();
  put('docs/HANDOFF.md', '\u00e9 \u{1f600}\n');
});
await changed('new text in 50 documents', true, () => many.slice(1).forEach(path => edit(path)()));
await changed('new text in 51 documents', false, () => many.forEach(path => edit(path)()));
await changed('an empty document', true, () => put('docs/HANDOFF.md', ''));
await changed('a new document in a directory that is no input', false, () => put('docs/adr/0002-new.md', 'new\n'));
await changed('a deleted document', false, () => rmSync(join(work, 'CHANGELOG.md')));
await changed('a new name of a document', false, () =>
  renameSync(join(work, 'CHANGELOG.md'), join(work, 'docs/adr/changes.md')));
await changed('a commit without a change', true, () => {});
for (const [label, path] of [['source', 'engine/src/main.c'], ['test', 'engine/tests/case.cmake'],
  ['threshold', 'engine/coverage-baseline.json'], ['test data', 'fixtures/board.kicad_pcb'],
  ['script', '.github/checks/verify.sh'], ['workflow', '.github/workflows/verify.yml'],
  ['build file', 'CMakeLists.txt'], ['rules of the static check', '.clang-tidy'],
  ['versions of the npm packages', 'adapters/tscircuit/package-lock.json'],
  ['document that the program has', 'docs/agent-guide.md'], ['file at the root', 'LICENSE'],
  ['list of the files that are no input', '.github/checks/not-inputs.txt']]) {
  await changed(`changed ${label}`, false, edit(path));
}
await changed('a new source', false, () => put('engine/src/new.c', 'new\n'));
await changed('a new document that is not in the list', false, () => put('docs/new.md', 'new\n'));
await changed('a deleted test', false, () => rmSync(join(work, 'engine/tests/case.cmake')));
await changed('a new name', false, () =>
  renameSync(join(work, 'engine/src/main.c'), join(work, 'engine/src/other.c')));
await changed('a source in the list of the documents', false, () =>
  appendFileSync(join(work, '.github/checks/not-inputs.txt'), 'engine/src/main.c\n'));
// unit_script_policy lists the files and refuses two names that differ only in capital
// letters. A list has no error if a file is absent, so the removal of the documents hid
// this fault. The index can have such names on each system.
async function twoNames(label, ...paths) {
  git(work, 'reset', '-q', '--hard', base);
  const blob = git(work, 'rev-parse', 'HEAD:docs/HANDOFF.md').trim();
  for (const path of paths) git(work, 'update-index', '--add', '--cacheinfo', `100644,${blob},${path}`);
  git(work, 'commit', '-q', '-m', 'names');
  const next = git(work, 'rev-parse', 'HEAD').trim();
  await check(label, [next], false);
  assert.throws(() => removeOtherFiles(args => git(work, ...args), readList(list), () => false),
    /capital letters/, label);
}
await twoNames('two document names that differ only in capital letters', 'docs/adr/probe.md', 'docs/adr/PROBE.md');
await twoNames('a new name of an old document in capital letters', 'docs/Handoff.md');
await twoNames('a document and an input that differ only in capital letters', 'changelog.md');
// Each directory of a path is also a name. On Windows, git status shows a fault here.
await twoNames('a file and a directory that differ only in capital letters', 'docs/adr/x', 'docs/adr/X/q.md');
await twoNames('two spellings of a directory', 'docs/adr/one.md', 'docs/ADR/two.md');
await twoNames('one letter as one and as two Unicode characters', 'docs/adr/\u00e9.md', 'docs/adr/e\u0301.md');
await twoNames('two small letters with one capital letter', 'docs/adr/s.md', 'docs/adr/\u017f.md');
// A complete run stops if git status is not clean, but the decision does not have the files.
// So only new text in a document of the earlier run is permitted, and only text that gives
// a clean checkout on each system. The index can have each of these entries on each system.
// A commit after "from" with another entry. It does not use the files of the checkout.
function entered(from, path, mode, text) {
  git(work, 'read-tree', from);
  let id = base;
  if (text !== undefined) {
    const source = join(root, 'blob');
    writeFileSync(source, text);
    id = git(work, 'hash-object', '-w', '--no-filters', source).trim();
  } else if (mode !== '160000') id = git(work, 'rev-parse', `${from}:${path}`).trim();
  git(work, 'update-index', '--add', '--cacheinfo', `${mode},${id},${path}`);
  return git(work, 'commit-tree', git(work, 'write-tree').trim(), '-p', from, '-m', 'entry').trim();
}
async function entry(label, path, mode, text) {
  const next = entered(base, path, mode, text);
  await check(label, [next], false, undefined,
    text === undefined || mode !== '100644' ? /special document: / : /not a plain text: |other rules for Git: /);
  return next;
}
const lineEnds = await entry('a document with CRLF against .gitattributes', 'cubic.yaml', '100644', 'review: false\r\n');
await entry('a document with CRLF', 'docs/HANDOFF.md', '100644', 'state\r\n');
await entry('a document with CR', 'docs/HANDOFF.md', '100644', 'one\rtwo\n');
await entry('a document with a zero byte', 'docs/HANDOFF.md', '100644', 'one\0two\n');
await entry('a document that is not UTF-8', 'docs/HANDOFF.md', '100644', Uint8Array.of(0xff, 0xfe, 0x41, 0x0a));
await entry('a document that is too large', 'docs/HANDOFF.md', '100644', 'x'.repeat(1024 * 1024 + 1));
await entry('a document with more bytes than characters', 'docs/HANDOFF.md', '100644', '\u6f22'.repeat(400_000));
await entry('a document that is a program', 'docs/HANDOFF.md', '100755');
await entry('a document that is a link', 'docs/HANDOFF.md', '120000', '../LICENSE');
await entry('a document that is a submodule', 'docs/HANDOFF.md', '160000');
await entry('other attributes in a directory with documents', 'docs/adr/.gitattributes', '100644', '*.md text eol=crlf\n');
// The earlier run can have attributes that make a checkout with other plain text not clean.
async function rules(label, expected, path, text, document = 'new\n', mode = '100644') {
  const first = entered(base, path, mode, text);
  const second = entered(first, 'docs/HANDOFF.md', '100644', document);
  await check(label, [second], expected, setup => { setup.run.head_sha = first; },
    expected ? undefined : /attributes that are not permitted: |special attributes: /);
  return second;
}
const permitted = await rules('the attributes text, eol=lf and whitespace', true, 'docs/.gitattributes',
  '# rules\n\n*.md text eol=lf\n/adr/** -text whitespace=cr-at-eol,-trailing-space\n');
const unclean = [
  await rules('the attribute ident', false, '.gitattributes', '*.md ident\n', '$Id: planted $\n'),
  await rules('the attribute working-tree-encoding', false, '.gitattributes',
    'docs/HANDOFF.md working-tree-encoding=ISO-8859-1\n', '\u6f22\n')];
for (const [label, path, text, mode] of [
  ['a filter such as LFS', '.gitattributes', '*.md filter=lfs diff=lfs merge=lfs -text\n'],
  ['an attribute in another directory', 'engine/.gitattributes', '*.c ident\n'],
  ['an attribute after permitted ones', '.gitattributes', '*.sh text\n*.md text eol=lf ident\n'],
  ['a macro', '.gitattributes', '[attr]plain ident\n*.md text\n'],
  ['a pattern in quotation marks', '.gitattributes', '"docs/HANDOFF.md" text\n'],
  ['attributes with CR', '.gitattributes', '*.md text\r\n'],
  ['attributes in capital letters', 'docs/.GITATTRIBUTES', '*.md ident\n'],
  ['attributes with a letter that macOS compares as "s"', 'docs/.gitattribute\u017f', '*.md ident\n'],
  ['attributes in a link', 'docs/.gitattributes', '../LICENSE', '120000']]) {
  await rules(label, false, path, text, 'new\n', mode);
}
const capital = entered(base, 'docs/agents/.GITATTRIBUTES', '100644', '*.md text\n');
await check('new text in attributes in capital letters',
  [entered(capital, 'docs/agents/.GITATTRIBUTES', '100644', '*.md -text\n')], false,
  setup => { setup.run.head_sha = capital; }, /other rules for Git: /);
// The settings of the computer can have attributes too.
mkdirSync(join(clone, '.git/info'), { recursive: true });
writeFileSync(join(clone, '.git/info/attributes'), '*.md ident\n');
answers.clear();
await check('an attribute from the settings of the computer', [documents], false, undefined,
  /settings of Git have the attribute ident/);
rmSync(join(clone, '.git/info/attributes'));
answers.clear();
await check('no attribute from the settings of the computer', [documents], true);
const shortName = 'docs/adr/PROBE-~1.MD';
git(work, 'reset', '-q', '--hard', base);
for (const path of ['docs/adr/PROBE-LONG-NAME.md', shortName]) {
  git(work, 'update-index', '--add', '--cacheinfo', `100644,${git(work, 'rev-parse', 'HEAD:LICENSE').trim()},${path}`);
}
git(work, 'commit', '-q', '-m', 'short name');
const shortNames = git(work, 'rev-parse', 'HEAD').trim();
await check('a document with the short name of another one', [shortNames], false);
// The removal of the files must not hide such a checkout from a complete run.
function removal(name, revision, ...settings) {
  const place = join(root, name);
  git(root, 'clone', '-q', '--no-checkout', work, place);
  const configured = settings.flatMap(pair => ['-c', pair.join('=')]);
  git(place, ...configured, 'checkout', '-q', '--detach', revision);
  removeOtherFiles(args => git(place, ...configured, ...args), readList(list), path => existsSync(join(place, path)));
  assert.equal(existsSync(join(place, 'cubic.yaml')), false);
}
removal('clean', base);
// The systems have different settings for line ends. Plain text is clean with each of them.
for (const convert of ['false', 'true', 'input']) {
  for (const end of ['lf', 'crlf', 'native']) {
    if (convert === 'input' && end === 'crlf') continue; // Git refuses this pair.
    for (const [name, revision] of [['text', documents], ['rules', permitted]]) {
      removal(`${name}-${convert}-${end}`, revision, ['core.autocrlf', convert], ['core.eol', end]);
    }
  }
}
pass('plain text gives a clean checkout with each setting of the line ends');
for (let count = 0; count < 10; count += 1) {
  assert.throws(() => removal(`lines-${count}`, lineEnds), /is not clean: .*cubic[.]yaml/s);
}
pass('a checkout with other line ends stops each job');
for (const [count, revision] of unclean.entries()) {
  assert.throws(() => removal(`rules-${count}`, revision), /not clean|git (status|checkout)/);
}
pass('a checkout that an attribute makes not clean stops each job');
if (process.platform === 'win32') {
  assert.throws(() => removal('short', shortNames), /is not clean: .*PROBE-/s);
  pass('a checkout with a short name of another file stops each job');
}
git(work, 'reset', '-q', '--hard', base);
if (process.platform !== 'win32') {
  await changed('another file mode', false, () => chmodSync(join(work, '.github/checks/verify.sh'), 0o755));
  await changed('a link', false, () => {
    rmSync(join(work, 'engine/src/main.c'));
    symlinkSync('../tests/case.cmake', join(work, 'engine/src/main.c'));
  });
}
// A pull request also uses the merge commit and the base.
git(work, 'reset', '-q', '--hard', base);
edit('engine/src/main.c')();
const source = commit();
const pull = setup => { setup.event.name = 'pull_request'; setup.event.ref = 'refs/pull/3/merge'; };
await check('a pull request with documents only', [documents, base], true, pull);
await check('a merge commit with another source', [source, documents, base], false, pull);
await check('a base with another source', [documents, source], false, pull);
await check('a base with a document that is not clean', [documents, lineEnds], false, pull);
await check('a merge commit with a document that is not clean', [lineEnds, documents, base], false, pull);
await check('a commit that does not exist', ['1'.repeat(40)], false);
await check('no commit', ['HEAD'], false);

// --- Image and tools ---------------------------------------------------------
const next = [documents];
const replace = (label, from, to) => setup => {
  setup.environment[label] = setup.environment[label].replace(from, to);
};
await check('another Linux image', next, false, replace('ubuntu-24.04', 'ubuntu24/1', 'ubuntu24/2'));
await check('another macOS image (compiler)', next, false, replace('macos-15', 'macos15/1', 'macos15/2'));
await check('another Windows image (compiler)', next, false, replace('windows-2025', 'win25/1', 'win25/2'));
await check('another version of an Ubuntu package', next, false, replace('ubuntu-24.04', 'apt=aa', 'apt=ab'));
await check('another OpenModelica', next, false, replace('ubuntu-24.04', 'modelica=bb', 'modelica=bc'));
await check('OpenModelica is not known', next, false, replace('ubuntu-24.04', ' modelica=bb', ''));
await check('another version of a Homebrew tool', next, false, replace('macos-15', 'jq=cc', 'jq=cd'));
await check('another ccache on macOS', next, false, replace('macos-15', 'ccache=cf', 'ccache=cg'));
await check('no ccache in one job on macOS', next, true, setup => {
  setup.jobs.push(job('macos (Debug 1/3)', 'macos-15', 'image=macos15/1 jq=cc ninja=ce'));
});
await check('no MSYS2 packages in one job on Windows', next, true, setup => {
  setup.jobs.push(job('msvc (Debug, 1/4)', 'windows-2025', 'image=win25/1'));
});
await check('another version of an MSYS2 package', next, false, replace('windows-2025', 'msys2=dd', 'msys2=de'));
await check('the current environment is not known', next, false, setup => {
  setup.environment = {};
});
// Two unknown values are not equal.
await check('no environment is known', next, false, setup => {
  for (const system of Object.keys(setup.environment)) setup.environment[system] = 'unknown';
  for (const entry of setup.jobs) if (entry.steps?.[1]) entry.steps[1].name = 'Environment unknown';
});
await check('one system has no answer about its tools', next, false, setup => {
  if (setup.event.label === 'macos-15') setup.noTools = true;
});
const jobOf = (setup, name) => setup.jobs.find(entry => entry.name.startsWith(name));
const record = text => setup => { jobOf(setup, 'engine (gcc)').steps[1].name = `Environment ${text}`; };
await check('one job had another image', next, false, record('image=ubuntu24/0 apt=aa'));
await check('one job has an unknown environment', next, false, record('unknown'));
await check('one job has an empty environment', next, false, record(''));
await check('one job has no image', next, false, record('apt=aa'));
await check('one job has a tool that is not known', next, false, record('image=ubuntu24/1 other=aa'));
await check('one job has no record', next, false, setup => { jobOf(setup, 'engine (gcc)').steps.pop(); });
await check('one job did not make its record', next, false, setup => {
  jobOf(setup, 'engine (gcc)').steps[1].conclusion = 'skipped';
});

// --- The earlier run ---------------------------------------------------------
for (const conclusion of ['failure', 'cancelled', 'skipped', 'timed_out', null]) {
  await check(`a job with the result ${conclusion}`, next, false, setup => {
    jobOf(setup, 'windows').conclusion = conclusion;
  });
}
await check('a run that is itself without jobs', next, false, setup => {
  setup.jobs = [...setup.jobs.slice(0, 1), { ...job('portable', 'ubuntu-24.04'), conclusion: 'skipped' },
    setup.jobs.at(-1)];
});
await check('no last job', next, false, setup => { setup.jobs.pop(); });
await check('no job on macOS', next, false, setup => {
  setup.jobs = setup.jobs.filter(entry => entry.labels[0] !== 'macos-15');
});
await check('another runner', next, false, setup => { jobOf(setup, 'windows').labels = ['self-hosted']; });
await check('a list of jobs that is not complete', next, false, setup => { setup.total = 101; });
for (const [label, values] of Object.entries({
  'a failed run': { conclusion: 'failure' }, 'a run that is not complete': { status: 'in_progress' },
  'a run of a pull request': { event: 'pull_request' }, 'a run of another workflow': { path: 'other.yml' },
  'a run of a fork': { head_repository: { full_name: 'other/copperline' } },
  'this run': { id: 9 }, 'a run at another source': { head_sha: source },
  'an old run': { created_at: new Date(now - maximumAge - 1000).toISOString() } })) {
  await check(label, next, false, setup => Object.assign(setup.run, values));
}
await check('no list of runs', next, false, setup => { setup.error = 'workflows'; });
await check('no list of jobs', next, false, setup => { setup.error = 'jobs'; });

// --- Events that always do a complete run ------------------------------------
for (const [label, values] of Object.entries({
  main: { ref: 'refs/heads/main', name: 'push' },
  'an integration branch': { ref: 'refs/heads/integration/phase-2', name: 'push' },
  'an integration branch by hand': { ref: 'refs/heads/integration/phase-2' },
  'a release branch': { ref: 'refs/heads/release-1.1' }, 'a tag': { ref: 'refs/tags/v1.0.0' },
  'a merge group': { name: 'merge_group' }, 'a second attempt': { attempt: '2' },
  'another event': { name: 'schedule' } })) {
  await check(label, [base], false, setup => Object.assign(setup.event, values));
}
assert.equal(alwaysComplete({ name: 'push', ref: 'refs/heads/mainline', attempt: '1' }), false);

// --- Parts -------------------------------------------------------------------
for (const text of ['', '# only\n', 'docs/*\n', '../x\n', '/docs/\n', '.github/checks/verify.sh\n', '.github/\n']) {
  assert.throws(() => readList(text), undefined, JSON.stringify(text));
}
pass('a list with a pattern, a check or no entry is refused');
assert.equal(sameEnvironment('image=a/1 apt=b', 'image=a/1 apt=b modelica=c'), true);
for (const text of ['image=a/1 image=a/1', 'image=a/1 ', 'image=a/1 apt=', 'image', 'image=${x}']) {
  assert.equal(sameEnvironment(text, 'image=a/1 apt=b'), false, text);
}
const versions = packageVersions('Package: one\nVersion: 1-2\nSHA256: x\n\nPackage: two\nVersion: 2\n');
const known = [versions, new Map([['omc', '5']])];
assert.deepEqual(unknownPackages('old 1\n', 'old 1\none 1-2\nkicad-symbols 9\nomc 5\n', ...known), []);
assert.deepEqual(unknownPackages('old 1\n', 'old 2\none 1-3\nother 1\nkicadx 1\nomc 6\n', ...known),
  ['old 2', 'one 1-3', 'other 1', 'kicadx 1', 'omc 6']);
pass('an installed package with another version is found');
const after = 'a 1\nb 3\nmingw-w64-ucrt-x86_64-jq 1.8\nmingw-w64-ucrt-x86_64-oniguruma 6\n';
assert.equal(upgradedPackages('a 1\r\nb 2\r\n', 'b 3\n',
  'mingw-w64-ucrt-x86_64-oniguruma 6\nmingw-w64-ucrt-x86_64-jq 1.8\n'), upgradedPackages(after));
assert.notEqual(upgradedPackages(after.replace('b 3', 'b 4')), upgradedPackages(after));
assert.throws(() => upgradedPackages('a 1\n'));
pass('the MSYS2 packages before and after an upgrade');

// The simulate job of run 51915725225 had an unknown environment: "omc" installed HDF5
// from Ubuntu, and only its own package list names it.
const omc = 'Package: omc\nDepends: clang, libomc (<< 2), libc6 (>= 2)\nPackage: libomc\nVersion: 1\n'
  + 'Pre-Depends: init:any\nDepends: omc, libhdf5-dev, libblas3 | libblas.so.3\nPackage: other\nDepends: qt\n';
assert.deepEqual(neededPackages(omc),
  ['clang', 'init', 'libblas.so.3', 'libblas3', 'libc6', 'libhdf5-dev']);
for (const text of ['', 'Package: libomc\n', omc.replace('clang', '--config')]) {
  assert.throws(() => neededPackages(text), undefined, text);
}
pass('the packages that OpenModelica needs');
const brew = brewTools('jq: oniguruma\nninja:\nccache: fmt zstd\n', 'jq 1.8\noniguruma 6\nninja 1.13\nother 1\n');
assert.deepEqual(Object.keys(brew), ['jq', 'ninja']);
const brewNow = installed => brewTools('jq: oniguruma\nninja:\nccache: fmt zstd\n', installed);
const complete = 'jq 1.8\noniguruma 6\nninja 1.13\nccache 4\nfmt 1\nzstd 1\n';
assert.equal(brewNow(complete).jq, brew.jq);
assert.notEqual(brewNow(complete.replace('oniguruma 6', 'oniguruma 7')).jq, brew.jq);
assert.notEqual(brewNow(complete.replace('zstd 1', 'zstd 2')).ccache, brewNow(complete).ccache);
for (const line of ['jq 1.8\n', 'ninja 1.13\n', 'oniguruma 6\n', 'fmt 1\n']) {
  assert.throws(() => brewNow(complete.replace(line, '')), undefined, line);
}
pass('each Homebrew tool has the versions of all that it needs');
const local = join(root, 'local');
mkdirSync(join(local, 'bash-5'), { recursive: true });
assert.equal(changedPackages(local, Date.now() + 60_000), false);
assert.equal(changedPackages(local, 0), true);
mkdirSync(join(local, 'mingw-w64-ucrt-x86_64-jq-1.8-1'));
assert.equal(changedPackages(local, Date.now() + 60_000), true);
assert.throws(() => changedPackages(join(root, 'none'), 0));
pass('a job that changed the MSYS2 packages is found');

// A check that lists files does not fail if a file is absent. In these directories, only
// unit_script_policy makes a list, and reuse.mjs examines the same names. A new list
// needs a decision: docs/agents/result-reuse.md.
const repository_root = join(checks, '..', '..');
const lists = [];
for (const directory of ['.github/checks', 'engine/tests', 'engine/cmake', 'engine/parts', '.']) {
  for (const name of readdirSync(join(repository_root, directory))) {
    if (!/[.]cmake$|^CMakeLists[.]txt$/.test(name)) continue;
    const text = readFileSync(join(repository_root, directory, name), 'utf8');
    if (/\$\{(CMAKE_|CP_PARTS_)?(SOURCE_DIR|ROOT)\}\/((docs|[.]agents|[.]pi)\/[^"\n]*)?[*]/.test(text)) lists.push(name);
  }
}
assert.deepEqual(lists, ['case_script_policy.cmake']);
pass('only one CMake list has the files of a directory with documents');

// No check can read a file that is no input, and the checkout stays clean.
git(work, 'reset', '-q', '--hard', base);
removeOtherFiles(args => git(work, ...args), readList(list), path => existsSync(join(work, path)));
for (const path of ['docs/HANDOFF.md', 'docs/adr', 'CHANGELOG.md']) assert.ok(!existsSync(join(work, path)), path);
for (const path of ['docs/agent-guide.md', 'LICENSE', '.github/checks/verify.sh', 'engine/src/main.c']) {
  assert.ok(existsSync(join(work, path)), path);
}
assert.equal(git(work, 'status', '--porcelain'), '');
assert.equal(git(work, 'rev-parse', 'HEAD').trim(), base);
git(work, 'sparse-checkout', 'disable');
assert.throws(() => removeOtherFiles(args => git(work, ...args), ['engine/'], () => true), /still in the checkout/);
pass('the files that are no input are not in the checkout');
console.log(`PASS reuse: ${passed} properties`);
