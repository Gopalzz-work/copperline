// Narrow reader for trusted, KiCad 10 overview sheets. Keep quoted atoms verbatim.
import { strict as assert } from 'node:assert';

export const all = (row,key) => row.filter(node => Array.isArray(node) && node[0]===key);
export function one(row,key) {
  const choices = all(row,key);
  assert.equal(choices.length,1,`Expected one ${key} in ${row[0]}`);
  return choices[0];
}
const value = atom => JSON.parse(atom);
export const property = (node,key) => all(node,'property').find(p=>value(p[1])===key);
export const uuid = node => value(one(node,'uuid')[1]);
export const compare = (a,b) => a.localeCompare(b,'en',{numeric:true});

export function parse(source) {
  const stack = [[]];
  for (const [atom] of source.matchAll(/"(?:\\.|[^"\\])*"|[()]|[^()\s"]+/gs)) {
    assert(stack.length<=64 && stack.length>0, 'Unsupported nesting');
    if (atom==='(') {
      const child = [];
      stack.at(-1).push(child);
      stack.push(child);
    } else if (atom===')') {
      stack.pop();
    } else {
      stack.at(-1).push(atom);
    }
  }
  assert.equal(stack.length,1);
  assert.equal(stack[0].length,1);
  const [root] = stack[0];
  assert.equal(root[0],'kicad_sch');
  assert.equal(one(root,'paper')[1],'"A4"');
  return root;
}
export function encode(node) {
  return Array.isArray(node) ? `(${node.map(encode).join(' ')})` : node;
}

const coords = point => `${Number(point[1])},${Number(point[2])}`;
const location = node => coords(one(node,'at'));
function block(sheet) {
  const name = value(property(sheet,'Sheetname')[2]);
  const ports = all(sheet,'pin').map(node=>({node,name:value(node[1]),type:node[2]}));
  return {name,sheet,ports,spare:[],supply:[],neighbors:new Set()};
}

// Follow each original stub, including a bend, from a hierarchical pin to its end.
// Refuse buses, branches, stacked pins and already-routed roots rather than guessing.
function walk(start,links,ends) {
  let point = start;
  const wires = [];
  for (let i=0; i<4; i++) {
    if (ends.has(point)) {
      const anchor = ends.get(point);
      assert(!anchor.used || anchor.node[0]==='symbol', 'Shared non-power terminal');
      anchor.used = true;
      return {wires,end:anchor.node};
    }
    const matches = links.filter(w=>!w.used && w.points.includes(point));
    assert.equal(matches.length,1,`Ambiguous wire at ${point}`);
    const wire = matches[0];
    wire.used = true;
    wires.push(wire.node);
    point = wire.points.find(other=>other!==point);
  }
  throw new Error('More than three stub segments');
}

export function model(source) {
  const root = parse(source);
  const allowed = new Set(['version','generator','generator_version','uuid','paper','title_block','lib_symbols','text','no_connect','wire','label','symbol','sheet','sheet_instances','embedded_fonts']);
  for (const node of root.slice(1)) assert(allowed.has(node[0]),`Unsupported root object ${node[0]}`);
  const blocks = all(root,'sheet').map(block).sort((a,b)=>compare(a.name,b.name));
  assert.equal(new Set(blocks.map(b=>b.name)).size,blocks.length);
  const ends = new Map();
  for (const node of root.filter(n=>['label','symbol','no_connect'].includes(n[0]))) {
    if (node[0]==='symbol') assert(['power:GND','power:+5V'].includes(value(one(node,'lib_id')[1])));
    assert(!ends.has(location(node)), 'Stacked terminals');
    ends.set(location(node),{node,used:false});
  }
  const links = all(root,'wire').map(node=>({node,points:all(one(node,'pts'),'xy').map(coords)}));
  const nets = new Map();
  for (const owner of blocks) {
    for (const port of owner.ports) {
      const {end,wires} = walk(location(port.node),links,ends);
      const term = {owner,port,end,wires};
      if (end[0]==='no_connect') {
        assert.equal(wires.length,0);
        owner.spare.push(term);
      } else if (end[0]==='symbol') {
        owner.supply.push(term);
      } else {
        const name = value(end[1]);
        if (!nets.has(name)) nets.set(name,[]);
        nets.get(name).push(term);
      }
    }
  }
  assert([...ends.values()].every(e=>e.used),'Terminal without a sheet pin');
  assert(links.every(w=>w.used),'Unclaimed wire');
  const edges = [];
  for (const [name,terms] of nets) {
    assert.equal(terms.length,2,`Not a point-to-point net: ${name}`);
    const [a,b] = terms;
    assert.notEqual(a.owner,b.owner);
    a.owner.neighbors.add(b.owner);
    b.owner.neighbors.add(a.owner);
    edges.push({name,terms});
  }
  return {root,blocks,edges:edges.sort((a,b)=>compare(a.name,b.name))};
}
