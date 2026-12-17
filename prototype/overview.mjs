// Read-only inputs. All KiCad commands run on fresh copies, never on the source.
import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { copyFileSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { copyLibraries, inspect } from './project-checks.mjs';
import { basename, join, resolve } from 'node:path';
import { overview } from './overview-layout.mjs';

const [exe,output,...sources] = process.argv.slice(2);
assert(exe && output && sources.length,'overview.mjs order.exe NEW_DIRECTORY SOURCE...');
const dir = resolve(output);
const cli = process.env.KICAD_CLI ?? 'kicad-cli';
const run = (...args) => execFileSync(cli,args,{timeout:60000,encoding:'utf8'});
const read = path=>readFileSync(path,'utf8');
const write = (path,data)=>writeFileSync(path,data,{flag:'wx'});
const save = (path,data)=>write(path,JSON.stringify(data,null,2));
const descriptions = process.env.COPPERLINE_CAPTIONS ? JSON.parse(read(process.env.COPPERLINE_CAPTIONS)) : {};

function compare(source) {
  const name = basename(source);
  const root = `${name}.kicad_sch`;
  const files = readdirSync(source,{withFileTypes:true}).filter(entry=>entry.isFile() &&
    (entry.name.endsWith('.kicad_sch') || entry.name===`${name}.kicad_pro` || entry.name.endsWith('.kicad_wks') ||
     ['fp-lib-table','sym-lib-table'].includes(entry.name))).map(entry=>entry.name);
  assert(files.includes(root),'No matching root schematic');
  const original = read(join(source,root));
  const start = performance.now();
  const {result,...stats} = overview(original,resolve(exe),descriptions[name]);
  const elapsed = performance.now()-start;
  assert.equal(overview(original,resolve(exe),descriptions[name]).result,result,'Nondeterministic layout');
  const target = join(dir,name);
  mkdirSync(target);
  const [before,after,resaved] = ['before','after','resaved'].map(stage=>{
    const folder = join(target,stage);
    mkdirSync(folder);
    for (const file of files) {
      copyFileSync(join(source,file),join(folder,file));
    }
    copyLibraries(source,folder,name);
    return folder;
  });
  const baseline = inspect(before,root,'baseline');
  writeFileSync(join(after,root),result);
  const trial = inspect(after,root,'candidate');
  for (const folder of [before,after]) {
    run('sch','export','pdf','-o',join(folder,'review.pdf'),join(folder,root));
  }
  assert.deepEqual(trial,baseline,'Netlist, sheet count or ERC changed');
  writeFileSync(join(resaved,root),result);
  run('sch','upgrade','--force',join(resaved,root));
  assert.deepEqual(inspect(resaved,root,'reopened'),baseline,'Re-save changed the netlist or ERC');
  for (const file of files.filter(f=>f.endsWith('.kicad_sch') && f!==root)) {
    assert(readFileSync(join(before,file)).equals(readFileSync(join(after,file))),`Child changed: ${file}`);
  }
  const report = {name, ...stats,layout_ms:elapsed, pages:trial.pages,components:trial.graph.refs.length,
    nets:trial.graph.nets.length,existing_erc_findings:trial.issues.length,
    existing_errors:trial.issues.filter(i=>JSON.parse(i)[2]==='error').length,
    straight:stats.lanes.filter(l=>l.legs===1).length};
  save(join(target,'comparison.json'),report);
  process.stdout.write(`${name}: ${report.pages} pages, ${report.components} parts, ${report.nets} nets, ${report.existing_erc_findings} unchanged ERC items, ${report.straight}/${report.lanes.length} straight paths, ${elapsed.toFixed(1)} ms\n`);
}
mkdirSync(dir);
for (const input of sources) compare(resolve(input));
