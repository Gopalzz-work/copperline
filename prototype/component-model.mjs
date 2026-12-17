// A drawing group is a geometric constraint, NOT a net. A crossing never creates a junction.
import { strict as assert } from 'node:assert';
import { all, one, parse, property, uuid, compare } from './overview-model.mjs';

const quarterTurns = new Map([[0,[1,0]],[90,[0,1]],[180,[-1,0]],[270,[0,-1]]]);
const decode = atom => JSON.parse(atom);
const step = mm => {
  const grid = Number(mm)/1.27;
  assert(Number.isFinite(grid) && Math.abs(grid-Math.round(grid))<0.00001,`Off grid: ${mm}`);
  return Math.round(grid);
};
const position = node => [step(node[1]),step(node[2])];
export const field = (node,key) => decode(property(node,key)[2]);
const bounds = (points,k) => [Math.min(...points.map(p=>p[k])),Math.max(...points.map(p=>p[k]))];

function symbol(node,libraries) {
  const at = one(node,'at');
  const [x,y] = position(at);
  const turn = quarterTurns.get(Number(at[3]));
  const mirror = all(node,'mirror')[0]?.[1];
  assert(turn && (!mirror || (mirror==='y' && at[3]==='0')),'Unsupported symbol transform');
  const [cos,sin] = turn;
  const lib = decode(one(node,'lib_id')[1]);
  const entry = libraries.get(lib);
  assert(entry,`Missing embedded symbol ${lib}`);
  const unit = Number(one(node,'unit')[1]);
  const members = all(entry,'symbol').filter(item=>{
    const [,n,style] = decode(item[1]).match(/_(\d+)_(\d+)$/) ?? [];
    return (Number(n)===unit || n==='0') && (style==='1'||style==='0');
  });
  const pins = members.flatMap(item=>all(item,'pin')).map(pin=>{
    const [dx,dy] = position(one(pin,'at'));
    return [x+(mirror==='y'?-dx:cos*dx-sin*dy),y-sin*dx-cos*dy];
  });
  assert(pins.length>0,`No usable pins on ${lib}`);
  return {node,lib,ref:field(node,'Reference'),value:field(node,'Value'),points:[[x,y],...pins],pins};
}

function entity(node,libraries) {
  const kind = node[0];
  if (kind==='symbol') return symbol(node,libraries);
  if (kind==='wire') {
    const points = all(one(node,'pts'),'xy').map(position);
    assert.equal(points.length,2);
    assert((points[0][0]===points[1][0]) !== (points[0][1]===points[1][1]),'Expected orthogonal wire');
    return {node,points};
  }
  const name = kind.endsWith('label') ? decode(node[1]) : '';
  return {node,name,points:[position(one(node,'at'))]};
}

function touches(a,b) {
  const left = a.pins ?? a.points;
  const right = b.pins ?? b.points;
  if (b.node[0]==='wire') {
    const [x1,x2] = bounds(right,0);
    const [y1,y2] = bounds(right,1);
    return left.some(([x,y])=>x1<=x && x<=x2 && y1<=y && y<=y2);
  }
  return left.some(([x,y])=>right.some(([u,v])=>u===x && v===y));
}

// Merge physical contacts, including pins in the middle of unsplit wires. Keep all
// existing wire ends and junction marks, even where the source has ERC findings.
function partition(items) {
  const groups=[];
  for (const item of items) {
    const group=[item];
    for (let i=groups.length-1;i>=0;--i) {
      if (groups[i].some(other=>touches(item,other)||touches(other,item))) {
        group.push(...groups.splice(i,1)[0]);
      }
    }
    groups.push(group);
  }
  return groups;
}

function axis(items,k) {
  const points = items.flatMap(item=>item.points);
  const [lo,hi] = bounds(points,k);
  assert(hi-lo<=240,'Oversized drawing group');
  const mask = Array(hi-lo).fill('.');
  for (const p of points) if (p[k]<hi) mask[p[k]-lo]='+';
  for (const entry of items.filter(item=>item.lib)) {
    const [a,b] = bounds(entry.points,k);
    mask.fill('#',a-lo,b-lo);
  }
  return {lo,size:hi-lo,mask:mask.join('')};
}

function describe(items) {
  const parts=items.filter(i=>i.lib && !i.lib.startsWith('power:')).sort((a,b)=>compare(a.ref,b.ref));
  const ports=items.filter(i=>i.name).sort((a,b)=>compare(a.name,b.name));
  const key=parts.map(p=>p.ref).join(' / ') || ports.map(p=>p.name).join(' / ') || uuid(items[0].node);
  return {items,parts,ports,key,axes:[axis(items,0),axis(items,1)]};
}

export function components(source) {
  const root=parse(source);
  const libraries=new Map(all(one(root,'lib_symbols'),'symbol').map(s=>[decode(s[1]),s]));
  const fixed = new Set(['version','generator','generator_version','uuid','paper','title_block','lib_symbols','text','embedded_fonts']);
  const movable = new Set(['label','hierarchical_label','junction','wire','symbol','no_connect']);
  const items=[];
  for (const node of root.slice(1)) {
    if (fixed.has(node[0])) continue;
    assert(movable.has(node[0]),`Unsupported drawing item ${node[0]}`);
    assert(!all(node,'locked').some(lock=>lock[1]!=='no'),'Locked item');
    items.push(entity(node,libraries));
  }
  assert(items.length>0 && items.length<=256,'Unsupported item count');
  const groups=partition(items).map(describe).sort((a,b)=>compare(a.key,b.key));
  assert(groups.length<=32,'Too many independent groups');
  return {root,groups};
}
