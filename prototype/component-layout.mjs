// Experimental sheet families. Positions are in 1.27 mm grid steps, not millimetres.
import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { all, one, property, compare, uuid, encode } from './overview-model.mjs';
import { components } from './component-model.mjs';
import { annotate, identity } from './component-notes.mjs';

const has = (group,role) => group.parts.some(p=>role.test(p.ref));
const is = role => group=>has(group,role);
const mm = x=>Number((x*1.27).toFixed(4));
const xy = (point,x,y) => point.splice(1,2,mm(x),mm(y));
const pos = node => one(node,'at');
const label = group=>group.ports[0]?.name ?? '';
const bySignal = (a,b)=>compare(label(a),label(b));

// A rigid interval belongs to a symbol, including its pins. Only wires stretch.
function place(group,cx,cy,width=0,height=0,reverse=false) {
  assert(!group.plan,`Duplicate placement of ${group.key}`);
  group.plan=group.axes.map(({size,mask,lo},k)=>{
    const target = mask.includes('+') || mask.includes('.') ? Math.max(k?height:width,size) : size;
    const min = Math.round((k?cy:cx)-target/2);
    assert(min>10 && min+target<(k?126:163),`Outside body: ${group.key}`);
    return {min,lo,reverse:k===0 && reverse,line:`${String(target).padStart(3,'0')}:${mask}`};
  });
}

function driver(groups,sections) {
  const device = groups.find(is(/^U/));
  const caps = groups.filter(is(/^C/)).sort(bySignal);
  const resistors = groups.filter(is(/^R/)).sort(bySignal);
  const probes = groups.filter(is(/^TP/));
  assert(caps.length===2 && resistors.length<=2 && probes.length<=8,'Unrecognized driver support circuit');
  // Match the bypass groups to the left and right supply pins by net name.
  const pin = g=>device.ports.find(p=>p.name===label(g));
  for (const g of [...caps,...resistors]) assert(pin(g),`Unknown driver signal ${label(g)}`);
  caps.sort((a,b)=>pin(a).points[0][0]-pin(b).points[0][0]);
  place(device,90,66,48,52);
  caps.forEach((g,i)=>place(g,67+46*i,38,0,10));
  resistors.forEach((g,i)=>place(g,26+17*i,67,0,14));
  probes.forEach((g,i)=>place(g,28+19*i,113,0,4));
  sections.push([17,47,'Enable bias'],[58,28,'Supply bypass'],[17,99,'Test points']);
}

function logic(groups,sections) {
  const gates = groups.filter(is(/^U/));
  const supply = gates.find(g=>!g.ports.length);
  const inputs = gates.filter(is(/^TP/));
  const other = gates.filter(g=>g!==supply && !inputs.includes(g));
  assert(supply && inputs.length===2 && other.length<=2,'Unsupported multi-unit arrangement');
  place(supply,137,54);
  inputs.forEach((g,i)=>place(g,83,42+i*25,54));
  other.forEach((g,i)=>place(g,51+i*71,92,45));
  for (const g of groups.filter(g=>!gates.includes(g))) {
    if (has(g,/^C/)) place(g,151,54);
    else if (has(g,/^J/)) place(g,33,53,31,28);
  }
  sections.push([15,29,'Contact loop'],[55,29,'Logic channels'],[126,29,'Logic supply']);
}

function plan(groups,sections) {
  const connectors = groups.filter(is(/^J/));
  const devices = groups.filter(is(/^U/));
  const filters = groups.filter(g=>has(g,/^R/) && has(g,/^C/) && !has(g,/^J/));
  if (devices.length>1) return logic(groups,sections);
  if (devices.length===1) return driver(groups,sections);
  if (connectors.length===1 && filters.length===2 && groups.length===3) {
    // This family has a right-facing input label and a left-facing output.
    place(connectors[0],37,66,26,12,true);
    filters.sort(bySignal).forEach((g,i)=>place(g,108,48+35*i,62,22,true));
    sections.push([16,31,'Switch connector'],[69,31,'Input conditioning']);
    return {connector:connectors[0],filters};
  }
  if (connectors.length===groups.length && groups.length===2) {
    groups.forEach((g,i)=>{
      place(g,82,48+i*36,49,10);
      sections.push([19,47+i*36,g.parts[0].ref]);
    });
    return;
  }
  if (groups.length===2 && !connectors.length && groups.every(is(/^TP/))) {
    if (groups.some(is(/^C/))) {
      groups.forEach(g=>place(g,has(g,/^C/)?65:122,66,26,26));
    } else groups.forEach((g,i)=>place(g,83,48+i*36,78));
    return;
  }
  assert.equal(groups.length,1,'Unsupported detail sheet topology');
  const [g] = groups;
  const outputLeft = g.ports.some(p=>p.node[0]==='hierarchical_label' &&
    one(p.node,'shape')[1]==='output' && Number(pos(p.node)[3])===180);
  const flip = outputLeft && has(g,/^C/) && has(g,/^R/) && has(g,/^J/);
  const height = has(g,/^J/) ? 16 : 32;
  place(g,85,67,has(g,/^D/)?102:87,has(g,/^D/)?45:height,flip);
}

function transform(axis,value) {
  const delta = axis.offset[value-axis.lo];
  assert(Number.isInteger(delta),'Missing native coordinate');
  return axis.min+(axis.reverse?axis.offset.at(-1)-delta:delta);
}
function setField(item,key,x,y,side) {
  const p=property(item.node,key);
  xy(pos(p),x,y);
  pos(p)[3] = Number(pos(item.node)[3])%180;
  const effects=one(p,'effects');
  const align=all(effects,'justify')[0];
  if (align) effects.splice(effects.indexOf(align),1);
  if (side) effects.push(['justify',side]);
}

function fields(item,x,y) {
  const ref=item.ref;
  const angle=Number(pos(item.node)[3]);
  if (ref.startsWith('#')) return;
  let dx=0;
  let dy=-6;
  let side;
  if (ref.startsWith('TP')) {
    if (angle===270) {
      dx=5;
      dy=-1.25;
      side='left';
    } else dy=-7;
  } else if (ref.startsWith('U')) {
    dx=-6;
    dy=Math.min(...item.pins.map(p=>p[1]-item.points[0][1]))-5;
  } else if (ref.startsWith('J')) {
    dy=Math.min(...item.pins.map(p=>p[1]-item.points[0][1]))-6;
  } else if (ref.startsWith('D') || angle%180===90) {
    dy=-5;
    if (item.lib==='Device:D_Schottky') dx=3;
  } else {
    dx=3;
    dy=-1.5;
    side='left';
  }
  setField(item,'Reference',x+dx,y+dy,side);
  setField(item,'Value',x+dx,y+dy+2.5,side);
}

function moveSymbol(item,x,y,flip) {
  const [oldX,oldY]=item.points[0];
  const at=pos(item.node);
  for (const prop of all(item.node,'property')) {
    const p=pos(prop);
    xy(p,x+Number(p[1])/1.27-oldX,y+Number(p[2])/1.27-oldY);
  }
  xy(at,x,y);
  if (flip && item.ref.startsWith('J')) {
    assert.equal(Number(at[3]),0);
    assert(!all(item.node,'mirror').length);
    item.node.splice(item.node.indexOf(at)+1,0,['mirror','y']);
  } else if (flip && Number(at[3])%180===90) {
    assert(item.lib==='Device:R','Unsupported reversed symbol');
    at[3]=(Number(at[3])+180)%360;
  } else if (flip) {
    assert(item.pins.every(p=>p[0]===oldX),'Cannot reflect asymmetric symbol');
  }
  fields(item,x,y);
}

function move(group) {
  const [a,b]=group.plan;
  const mapped = ([x,y])=>[transform(a,x),transform(b,y)];
  for (const item of group.items) {
    const {node,points}=item;
    if (node[0]==='wire') {
      all(one(node,'pts'),'xy').forEach((p,i)=>xy(p,...mapped(points[i])));
      one(one(node,'stroke'),'width')[1]=0.254;
    } else if (item.lib) {
      moveSymbol(item,...mapped(points[0]),a.reverse);
    } else {
      xy(pos(node),...mapped(points[0]));
      if (a.reverse && item.name) {
        const direction=(Number(pos(node)[3])+180)%360;
        assert([0,180].includes(direction),'Unexpected vertical label');
        pos(node)[3]=direction;
        one(one(node,'effects'),'justify')[1]=direction?'right':'left';
      }
    }
  }
}

// Join matching local labels only in the free corridor between connector and filters.
// Both existing anchors stay on the wire. No inferred connection to a similar name.
function bridge({connector,filters}) {
  const links = filters.map(group=>{
    const local = group.ports.filter(p=>p.node[0]==='label');
    assert.equal(local.length,1);
    const same = connector.ports.filter(p=>p.node[0]==='label' && p.name===local[0].name);
    assert.equal(same.length,1);
    const [a,b]=[same[0],local[0]].map(p=>pos(p.node).slice(1,3));
    return {a,b,key:uuid(local[0].node)};
  });
  const [upper,lower]=links;
  assert(upper.b[1]<upper.a[1] && upper.a[1]<lower.a[1] && lower.a[1]<lower.b[1],
    'Refuse crossed channel order');
  const mid=mm(63);
  return links.flatMap(({a,b,key})=>{
    assert(a[0]<mid && mid<b[0]);
    const points=[a,[mid,a[1]],[mid,b[1]],b];
    return points.slice(1).map((end,i)=>['wire',['pts',['xy',...points[i]],['xy',...end]],
      ['stroke',['width',0.254],['type','default']],['uuid',identity(`${key}:bridge:${i}`)]]);
  });
}

export function layout(source,exe,context) {
  const {root,groups}=components(source);
  const sections=[];
  const channels=plan(groups,sections);
  assert(groups.every(g=>g.plan),'No safe position for a group');
  const axes=groups.flatMap(g=>g.plan);
  const input=axes.map(a=>`${a.line}\n`).join('');
  const output=execFileSync(exe,[],{input,encoding:'utf8',timeout:3000}).trim().split(/\r?\n/);
  assert.equal(output.length,axes.length);
  axes.forEach((a,i)=>{a.offset=output[i].split(' ').map(Number);});
  groups.forEach(move);
  const parts=groups.flatMap(g=>g.parts).sort((a,b)=>compare(a.ref,b.ref));
  const notes=annotate(root,parts,sections,context);
  if (channels) notes.push(...bridge(channels));
  const result=`(kicad_sch\n${[...root.slice(1),...notes].map(encode).join('\n')}\n)\n`;
  return {result,groups:groups.length,parts:parts.length,ids:parts.map(p=>uuid(p.node))};
}
