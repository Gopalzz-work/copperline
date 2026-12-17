import { strict as assert } from 'node:assert';
import { createHash } from 'node:crypto';
import { all, one, uuid, compare } from './overview-model.mjs';

const mm = v => Number((1.27*v).toFixed(3));
export function identity(key) {
  const h=createHash('sha256').update(key).digest('hex');
  return `"${h.slice(0,8)}-${h.slice(8,12)}-4${h.slice(13,16)}-9${h.slice(17,20)}-${h.slice(20,32)}"`;
}
function rule(x,y,x2,y2) {
  return ['polyline',['pts',['xy',mm(x),mm(y)],['xy',mm(x2),mm(y2)]],
    ['stroke',['width',0.2],['type','default'],['color',61,94,131,1]],['fill',['type','none']]];
}
function text(str,x,y,size=1.4,bold=false) {
  return ['text',JSON.stringify(str),['at',mm(x),mm(y),0],
    ['effects',['font',['size',size,size],['bold',bold?'yes':'no']],['justify','left']]];
}

// Use the exported graph, not apparent wire proximity, for every service entry.
function service(parts,nets) {
  const devices=parts.filter(p=>/^[JU]/.test(p.ref));
  const targets=devices.length ? devices : parts;
  const pins=[];
  for (const ref of new Set(targets.map(p=>p.ref))) {
    for (const [node,name] of nets) {
      if (node.startsWith(`${ref}.`)) {
        const net=name.startsWith('unconnected-') ? 'OPEN' : name;
        pins.push([node,net]);
      }
    }
  }
  pins.sort(([a],[b])=>compare(a,b));
  assert(pins.length<=18 && pins.every(([a,b])=>a.length<13 && b.length<=30),'Service table too large');
  return pins;
}

function moveNotes(root,output,hasBank) {
  const notes=all(root,'text').sort((a,b)=>Number(one(a,'at')[2])-Number(one(b,'at')[2]));
  if (!notes.length) return;
  assert(!hasBank,'No room below the test bank');
  const lines=notes.map(note=>JSON.parse(note[1]).split('\n').length);
  let y=127-2*lines.reduce((a,b)=>a+b,0)-2*(lines.length-1);
  assert(y>=102,'Too many source notes');
  output.push(rule(14,y-3,220,y-3));
  notes.forEach((node,i)=>{
    one(node,'at').splice(1,3,mm(14),mm(y),0);
    one(one(node,'effects'),'justify').splice(1,2,'left','top');
    y+=2*lines[i]+2;
  });
}

export function annotate(root,parts,sections,{title,path,nets,errors}) {
  const pins=service(parts,nets);
  const output=[text(title,14,15,2.8,true),text(`SHEET   /   ${path}`,14,21,1.45,true),
    text('COMPONENTS    /    REVIEW COPY',165,15,1.7,true),rule(14,25,220,25),
    rule(161,29,161,98),text('Pin and net index',166,31,1.8,true),
    text('PIN',166,37,1.25,true),text('EXPORTED NET',183,37,1.25,true),rule(166,40,220,40)];
  if (errors) output.push(text(`ERC: ${errors} existing errors on this sheet`,139,21,1.45,true));
  pins.forEach(([pin,net],i)=>{
    const y=44+i*3.25;
    output.push(text(pin,166,y,1.35,true),text(net,183,y,1.35));
  });
  const dnp=parts.filter(p=>all(p.node,'dnp').some(n=>n[1]==='yes'));
  if (dnp.length) output.push(text(`Not fitted: ${dnp.map(p=>p.ref).join(', ')}`,166,98,1.45,true));
  for (const [x,y,caption] of sections) output.push(text(caption,x,y,1.55,true));
  moveNotes(root,output,sections.some(([,y])=>y>=99));
  output.forEach((node,i)=>node.push(['uuid',identity(`${uuid(root)}:service:${i}`)]));
  return output;
}
