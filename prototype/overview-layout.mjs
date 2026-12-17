// Prototype: order the signal graph, align adjacent interfaces and nest longer links.
import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { all, compare, encode, model, one, property, uuid } from './overview-model.mjs';

const mm = n => Number((n*1.27).toFixed(3));
const xy = (x,y) => [mm(x),mm(y)];
const at = (node,x,y,angle=0) => one(node,'at').splice(1,3,...xy(x,y),angle);
const nameOf = node => JSON.parse(one(node,'lib_id')[1]);
const point = (x,y) => ['xy',...xy(x,y)];
const terminalOrder = (a,b) => compare(a.port.name,b.port.name);
function identity(seed) {
  const h = createHash('sha256').update(seed).digest('hex');
  return `"${h.slice(0,8)}-${h.slice(8,12)}-4${h.slice(13,16)}-b${h.slice(17,20)}-${h.slice(20,32)}"`;
}
function title(key,words,x,y,size=1.45) {
  return ['text',JSON.stringify(words),['at',...xy(x,y),0],['effects',['font',['size',size,size],['bold','yes']],['justify','left']],['uuid',identity(key)]];
}
function justify(node,...flags) {
  const effects = one(node,'effects');
  const setting = all(effects,'justify')[0];
  if (setting) setting.splice(1,setting.length-1,...flags);
  else effects.push(['justify',...flags]);
}
function placePort(term,x,y,angle) {
  assert(!term.port.placed,'Port placed twice');
  term.port.placed = true;
  at(term.port.node,x,y,angle);
  justify(term.port.node,angle===180 || angle===270 ? 'left' : 'right');
}
function placeBlock(b,x,y,w,h) {
  assert(x>=12 && x+w<=222 && y+h<=127,'Sheet outside drawing frame');
  Object.assign(b,{x,y,w,h});
  const sheet = b.sheet;
  at(sheet,x,y);
  one(sheet,'at').pop();
  one(sheet,'size').splice(1,2,...xy(w,h));
  at(property(sheet,'Sheetname'),x,y-4);
  at(property(sheet,'Sheetfile'),x,y-1);
  justify(property(sheet,'Sheetfile'),'left','bottom');
  const auto = all(sheet,'fields_autoplaced')[0];
  if (auto) auto[1]='no';
}

function plan(blocks,edges,binary) {
  const hub = blocks.toSorted((a,b)=>b.ports.length-a.ports.length)[0];
  const islands = blocks.filter(b=>!b.neighbors.size);
  const leaves = blocks.filter(b=>b.neighbors.size===1 && b.neighbors.has(hub));
  const core = [hub,...blocks.filter(b=>b!==hub && !leaves.includes(b) && !islands.includes(b))];
  assert(core.length>=2 && core.length<=4 && leaves.length<=2 && islands.length<=1,'Outside overview trial limits');
  const index = b=>core.indexOf(b);
  const pairs = [];
  for (const {terms} of edges) {
    const [a,b] = terms;
    if (index(a.owner)<0 || index(b.owner)<0) continue;
    const reverse = a.port.type==='input' || b.port.type==='output';
    const [from,to] = reverse ? [b,a] : [a,b];
    pairs.push(`${index(from.owner)}${index(to.owner)}`);
  }
  const input = `${core.length}${pairs.sort().join('')}`;
  const sequence = execFileSync(binary, [], {input,encoding:'utf8',timeout:3000});
  assert.equal([...sequence].sort().join(''),core.map(index).join(''),'Invalid column permutation');
  const columns = [...sequence].map(i=>core[Number(i)]);
  const left = leaves.length ? 56 : 16;
  const width = leaves.length ? 26 : 32;
  const step = Math.floor((219-left-width)/(core.length-1));
  columns.forEach((b,i)=>placeBlock(b,left+i*step,38,width,b===hub?51:36));
  leaves.forEach((b,i)=>placeBlock(b,14,37+i*21,22,11));
  islands.forEach(b=>placeBlock(b,188,b.supply.length?109:116,29,10));
  return {hub,columns,leaves,islands};
}

function wires(objects,term,points) {
  for (let i=1;i<points.length;i++) {
    const [a,b]=[points[i-1],points[i]];
    assert((a[0]===b[0]) !== (a[1]===b[1]),'Zero-length or diagonal wire');
    const wire = term.wires[i-1] ?? ['wire',['pts'],['stroke',['width',0],['type','default']],['uuid',identity(`${uuid(term.port.node)}:leg:${i}`)]];
    one(wire,'pts').splice(1,2,point(...a),point(...b));
    one(one(wire,'stroke'),'width')[1]=0.254;
    objects.push(wire);
    objects.routes.push({owner:term.end,points:[a,b]});
  }
}
function auxiliary(objects,b) {
  b.spare.sort(terminalOrder).forEach((term,i)=>{
    const x = i%2 ? b.x+b.w : b.x;
    const y = b.y+31+2*Math.floor(i/2);
    assert(y<b.y+b.h,'No-connect bank too large');
    placePort(term,x,y,i%2?0:180);
    one(term.end,'at').splice(1,2,...xy(x,y));
    objects.push(term.end);
  });
  const used = new Map();
  b.supply.sort(terminalOrder).forEach((term,i)=>{
    const power = term.end;
    const ground = nameOf(power)==='power:GND';
    const x = ground ? b.x+3 : b.x+b.w-2-i*5;
    const y = ground ? b.y+b.h : b.y;
    const endY = y+(ground?4:-4);
    placePort(term,x,y,ground?270:90);
    if (used.has(power)) {
      wires(objects,term,[[x,y],[x,endY],[used.get(power),endY]]);
      return;
    }
    used.set(power,x);
    at(power,x,endY);
    for (const p of all(power,'property')) {
      at(p,x,endY+(ground?4:-3));
      const effects = one(p,'effects');
      const align = all(effects,'justify')[0];
      if (align) effects.splice(effects.indexOf(align),1);
    }
    objects.push(power);
    wires(objects,term,[[x,y],[x,endY]]);
  });
}

function connect(objects,edges,{columns,leaves}) {
  const adjacent = new Map();
  const returns = [];
  for (const edge of edges) {
    const [l,r] = edge.terms.toSorted((a,b)=>a.owner.x-b.owner.x);
    const gap = columns.indexOf(r.owner)-columns.indexOf(l.owner);
    assert(gap>=1,'Unsupported connection');
    if (gap===1) {
      if (!adjacent.has(l.owner)) adjacent.set(l.owner,[]);
      adjacent.get(l.owner).push({l,r,name:edge.name});
    } else returns.push({l,r,gap,name:edge.name});
  }
  const lanes = [];
  for (const [block,links] of adjacent) {
    const leaf = leaves.includes(block);
    assert(links.length<=(leaf?2:6),'Too many adjacent lanes');
    links.sort((a,b)=>terminalOrder(a.l,b.l));
    links.forEach(({l,r,name},i)=>{
      const x = block.x+block.w;
      const right = r.owner.x;
      const y = block.y+(leaf?4:7)+i*4;
      placePort(l,x,y,0);
      placePort(r,right,y,180);
      const mid = Math.floor((x+right)/2-name.length*0.55);
      assert(mid>x && mid+name.length<right,'Label will not fit');
      at(l.end,mid,y);
      justify(l.end,'left','bottom');
      objects.push(l.end);
      wires(objects,l,[[x,y],[right,y]]);
      lanes.push({name,legs:1});
    });
  }
  const assigned = new Map();
  function offset(block) {
    const i = assigned.get(block)??0;
    assigned.set(block,i+1);
    assert(i<4,'No space for another feedback pin');
    return 4+i*5;
  }
  returns.sort((a,b)=>a.gap-b.gap || compare(a.name,b.name));
  assert(returns.length<=4,'Too many feedback lanes');
  returns.forEach(({l,r,name},i)=>{
    const a = l.owner;
    const b = r.owner;
    const x = a.x+a.w-offset(a);
    const right = b.x+offset(b);
    const y = 94+i*4;
    placePort(l,x,a.y+a.h,270);
    placePort(r,right,b.y+b.h,270);
    wires(objects,l,[[x,a.y+a.h],[x,y],[right,y],[right,b.y+b.h]]);
    at(l.end,Math.floor((x+right)/2-name.length*0.55),y);
    justify(l.end,'left','bottom');
    objects.push(l.end);
    lanes.push({name,legs:3});
  });
  return lanes;
}

// Reject intersections between independent routes. Include touching tips and overlaps.
function verifyRoutes(routes) {
  const lines = routes.map(({owner,points})=>({
    owner, bounds:[0,1].map(k=>[Math.min(...points.map(p=>p[k])),Math.max(...points.map(p=>p[k]))])
  }));
  for (const [i,a] of lines.entries()) {
    for (const b of lines.slice(0,i)) {
      if (a.owner===b.owner) continue;
      const separate = a.bounds.some(([lo,hi],axis)=>hi<b.bounds[axis][0] || lo>b.bounds[axis][1]);
      assert(separate,'Independent routes touch or cross');
    }
  }
}

export function overview(source,binary,captions={}) {
  const {root,blocks,edges}=model(source);
  const layout=plan(blocks,edges,binary);
  const objects=[];
  objects.routes=[];
  const lanes=connect(objects,edges,layout);
  for (const b of blocks) {
    auxiliary(objects,b);
    assert(b.ports.every(p=>p.placed),`Unplaced pin on ${b.name}`);
  }
  verifyRoutes(objects.routes);
  const note=all(root,'text');
  assert(note.length<=1);
  if (note.length) at(note[0],14,130);
  const name=JSON.parse(one(one(root,'title_block'),'title')[1]);
  objects.push(title('overview:title',name,14,15,2.65));
  if (captions.summary) objects.push(title('overview:flow',captions.summary,14,21,1.45));
  for (const b of blocks) {
    if (typeof captions[b.name] === 'string') {
      assert(captions[b.name].length<=20,'Caption too wide');
      objects.push(title(`caption:${uuid(b.sheet)}`,captions[b.name],b.x,b.y-8,1.65));
    }
  }
  objects.push(title('overview:legend','INTERFACES     /     OVERVIEW',165,15,1.8));
  const map=edges.flatMap(edge=>edge.terms.filter(t=>t.owner===layout.hub).map(t=>[t.port.name,edge.name]));
  map.sort((a,b)=>compare(a[0],b[0]));
  objects.push(title('overview:map',`${layout.hub.name}    /    Signal index`,14,111,1.6));
  map.forEach(([pin,net],i)=>objects.push(title(`overview:${pin}`,`${pin}    ${net}`,14+33*Math.floor(i/2),116+4*(i%2),1.35)));
  const stable = root.slice(1).filter(n=>!['wire','label','symbol','no_connect','sheet_instances','embedded_fonts'].includes(n[0]));
  const tail = root.slice(1).filter(n=>['sheet_instances','embedded_fonts'].includes(n[0]));
  const result = `(kicad_sch\n${[...stable,...objects,...tail].map(encode).join('\n')}\n)\n`;
  return {result,columns:layout.columns.map(b=>b.name),lanes,map,segments:objects.routes.length};
}
