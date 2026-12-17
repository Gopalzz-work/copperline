import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { copyFileSync, existsSync, lstatSync, mkdirSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';

const read = path=>readFileSync(path,'utf8');
const cli = process.env.KICAD_CLI ?? 'kicad-cli';
const run = (...args) => execFileSync(cli,args,{timeout:60000,encoding:'utf8'});

export function copyLibraries(source,folder,name) {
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
export function inspect(folder,root,stage) {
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
