// Prepare a KiCad board for the comparison, and put the tracks of a router in it.
import { spawnSync } from "node:child_process";
import { copyFileSync, existsSync, readFileSync, writeFileSync } from "node:fs";
import { readSession } from "./board.mjs";

// The lists directly in the board, as text ranges.
export function* topLists(text) {
  let depth = 0;
  let start = 0;
  let quoted = false;
  for (let i = 0; i < text.length; i += 1) {
    const c = text[i];
    if (quoted) {
      if (c === "\\") i += 1;
      else if (c === "\"") quoted = false;
    } else if (c === "\"") {
      quoted = true;
    } else if (c === "(") {
      depth += 1;
      if (depth === 2) start = i;
    } else if (c === ")") {
      depth -= 1;
      if (depth === 1) {
        const item = text.slice(start, i + 1);
        yield { kind: /^\(([a-z_]+)/.exec(item)?.[1], item, start, end: i + 1 };
      }
    }
  }
}

// The text between the quotes, as it is in the file.
const netOf = (item) => /\(net "((?:[^"\\]|\\.)*)"\)/.exec(item)?.[1] ?? "";

// Nets with their number of pads, in the order of their names.
function padCounts(lists) {
  const counts = new Map();
  for (const { item } of lists.filter(({ kind }) => kind === "footprint")) {
    for (const [, net] of item.matchAll(/\(pad "[\s\S]*?\(net "((?:[^"\\]|\\.)*)"\)/g)) {
      counts.set(net, (counts.get(net) ?? 0) + 1);
    }
  }
  return new Map([...counts].sort(([a], [b]) => (a < b ? -1 : 1)));
}

// Nets that keep their tracks: each pair of a differential signal, and each eighth
// of the other nets. So each board has locked copper that no router can move.
export function reservedNets(counts) {
  const names = [...counts.keys()].filter((name) => name !== "" && counts.get(name) > 1);
  const partner = (name) => {
    const match = /^(.*?)([+-]|_?[PN])$/.exec(name);
    if (!match) return null;
    const other = { "+": "-", "-": "+", P: "N", N: "P", _P: "_N", _N: "_P" }[match[2]];
    return counts.has(match[1] + other) ? match[1] + other : null;
  };
  const pairs = names.filter((name) => partner(name) !== null);
  const others = names.filter((name) => partner(name) === null);
  // The nets with the most pads are power nets: the routers get them.
  const small = others.filter((name) => counts.get(name) <= 6);
  return new Set([...pairs, ...small.filter((_, i) => i % 8 === 0)]);
}

const copper = new Set(["segment", "arc", "via"]);

export function removeTracks(text) {
  const lists = [...topLists(text)];
  const reserved = reservedNets(padCounts(lists));
  let out = "";
  let last = 0;
  let removed = 0;
  for (const { kind, item, start, end } of lists) {
    const locked = /\(locked yes\)/.test(item);
    if (copper.has(kind) && !locked && !reserved.has(netOf(item))) {
      out += text.slice(last, start);
      last = end;
      removed += 1;
    }
  }
  return { text: out + text.slice(last), reserved: [...reserved], removed };
}

// Copy a board with its project and rules, save it with the installed KiCad and
// remove the tracks for the routers.
export function prepareBoard(kicad, source, target) {
  const base = source.replace(/\.kicad_pcb$/, "");
  copyFileSync(source, target);
  for (const end of [".kicad_pro", ".kicad_dru"]) {
    if (existsSync(base + end)) copyFileSync(base + end, target.replace(/\.kicad_pcb$/, end));
  }
  const run = spawnSync(kicad, ["pcb", "upgrade", "--force", target], { encoding: "utf8" });
  if (run.status !== 0) throw new Error(`KiCad cannot save ${source}: ${run.stderr}`);
  const { text, reserved, removed } = removeTracks(readFileSync(target, "utf8"));
  writeFileSync(target, text);
  writeFileSync(`${target}.reserved`, reserved.map((name) => `${name}\n`).join(""));
  return { reserved: reserved.length, removed };
}

const mm = (nm) => String(Number((nm / 1e6).toFixed(6)));

// names is the file that copperline-router-trial wrote: the origin, the layers, the
// nets and the via types of the job.
export function withRoutes(text, session, names) {
  const { wires, vias } = readSession(session);
  const at = ({ x, y }) => `${mm(names.origin[0] + x * 1000)} ${mm(names.origin[1] - y * 1000)}`;
  const net = (item) => `(net "${names.nets[Number(item.net.slice(1))]}")`;
  const lines = [];
  for (const wire of wires.filter((item) => !item.locked)) {
    const layer = names.layers[Number(wire.layer.slice(1))];
    wire.points.slice(1).forEach((to, i) => lines.push(`\t(segment (start ${at(wire.points[i])})`
      + ` (end ${at(to)}) (width ${mm(wire.width * 1000)}) (layer "${layer}") ${net(wire)})`));
  }
  for (const via of vias.filter((item) => !item.locked)) {
    const type = names.vias[Number(via.stack.slice(1))];
    lines.push(`\t(via (at ${at(via)}) (size ${mm(type.size)}) (drill ${mm(type.drill)})`
      + ` (layers "${names.layers[0]}" "${names.layers.at(-1)}") ${net(via)})`);
  }
  const end = text.lastIndexOf(")");
  return `${text.slice(0, end)}${lines.join("\n")}\n)\n`;
}
