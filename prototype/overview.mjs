// Read-only inputs. All KiCad commands run on fresh copies, never on the source.
import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { copyFileSync, existsSync, lstatSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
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

function copyLibraries(source,folder,name) {
  const lib = join(source,'lib');
  const local = join(lib,`${name}.pretty`);
  if (!existsSync(lib)) return;
  assert(lstatSync(lib).isDirectory(),'Refuse linked library');
  if (!existsSync(local)) return;
  assert(lstatSync(local).isDirectory(),'Refuse linked footprints');
  const dest = join(folder,'lib',`${name}.pretty`);
  mkdirSync(dest,{recursive:true});
  for (const item of readdirSync(local,{withFileTypes:true})) {
    if (item.isFile() && item.name.endsWith('.kicad_mod')) {
      copyFileSync(join(local,item.name),join(dest,item.name));
    }
  }
}

// Test oracle for KiCad 10 XML. Compare all fitted and DNP component references,
// net names and individual component pins, not the number of connections alone.
function parseGraph(xml) {
  const refs = [...xml.matchAll(/<comp ref="([^"]+)">/g)].map(m=>m[1]).sort();
  const nets = [...xml.matchAll(/<net\s+[^>]*?\bname="([^"]+)"[^>]*>([\s\S]*?)<\/net>/g)].map(([,name,body])=>{
    const pins = [...body.matchAll(/<node ref="([^"]+)" pin="([^"]+)"/g)].map(([,ref,pin])=>`${ref}.${pin}`).sort();
    return [name,...pins].join(' ');
  }).sort();
  assert(refs.length && nets.length,'Empty netlist');
  assert.equal(nets.length,[...xml.matchAll(/<net /g)].length);
  assert.equal([...xml.matchAll(/<node ref="[^"]+" pin="[^"]+"/g)].length,[...xml.matchAll(/<node /g)].length);
  return {refs,nets};
}
function inspect(folder,root,stage) {
  const prefix = join(folder,stage);
  const schematic = join(folder,root);
  run('sch','export','netlist','--format','kicadxml','-o',`${prefix}.xml`,schematic);
  run('sch','erc','--format','json','-o',`${prefix}.erc.json`,schematic);
  const graph = parseGraph(read(`${prefix}.xml`));
  const {sheets} = JSON.parse(read(`${prefix}.erc.json`));
  const issues = sheets.flatMap(s=>s.violations.map(v=>JSON.stringify([
    s.path,v.type,v.severity,v.description,v.items.map(item=>item.uuid).sort(),
  ]))).sort();
  return {graph,issues,pages:sheets.length};
}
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
