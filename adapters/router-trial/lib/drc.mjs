// The rules check of KiCad, after it fills the zones again.
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";

// KiCad stops a list at this length without a message.
const limitOf = (type) => (type === "clearance" || type === "unconnected_items" ? 499 : 199);

// KiCad writes some characters of a net name in the board file as words.
const words = { dblquote: '"', quote: "'", lt: "<", gt: ">", backslash: "\\", slash: "/", bar: "|",
  comma: ",", colon: ":", space: " ", dollar: "$", tab: "\t", return: "\n", brace: "{" };
export const plainName = (name) => name.replace(/\{([a-z]+)\}/g, (all, word) => words[word] ?? all);

// The net in a text such as "Track [n4] on F.Cu, length 0.1 mm". A name that is not
// on the board is "?", which counts as an open net.
function netOf({ description }, known) {
  const name = /\[(.*)\]/.exec(description)?.[1];
  return known.has(name) ? name : "?";
}

const place = ({ description, pos }) => `${description} ${pos?.x} ${pos?.y}`;

// report is the JSON report of KiCad, and nets has the plain names of all nets.
export function readReport(report, nets) {
  const found = report.violations.map(({ type, items }) =>
    ({ type, key: JSON.stringify([type, ...items.map(place).sort()]) }));
  const counts = {};
  for (const { type } of found) counts[type] = (counts[type] ?? 0) + 1;
  const lists = [...Object.entries(counts), ["unconnected_items", report.unconnected_items.length]];
  const open = new Set(report.unconnected_items.flatMap((item) =>
    item.items.map((one) => netOf(one, nets))));
  return { counts, found, unconnected: report.unconnected_items.length, open: [...open].sort(),
    cut: lists.filter(([type, count]) => count >= limitOf(type)).map(([type]) => type),
    version: report.kicad_version };
}

export function drcOf(kicad, board, nets) {
  const file = `${board}.drc.json`;
  const run = spawnSync(kicad, ["pcb", "drc", "--refill-zones", "--save-board", "--all-track-errors",
    "--severity-error", "--format", "json", "--output", file, board], { encoding: "utf8" });
  if (run.status !== 0) throw new Error(`KiCad cannot check ${board}: ${run.stdout}${run.stderr}`);
  return readReport(JSON.parse(readFileSync(file, "utf8")), nets);
}

// The errors that the board did not have before routing. The type and the objects
// make an error, not the number of errors: an old error can go away.
export function newErrors(before, after) {
  const old = new Map();
  for (const { key } of before.found) old.set(key, (old.get(key) ?? 0) + 1);
  const counts = {};
  for (const { type, key } of after.found) {
    const left = old.get(key) ?? 0;
    if (left > 0) old.set(key, left - 1);
    else counts[type] = (counts[type] ?? 0) + 1;
  }
  // The length of the list of open connections before routing is not important.
  const cut = [...new Set([...before.cut.filter((type) => type !== "unconnected_items"), ...after.cut])];
  return { counts, unconnected: after.unconnected, open: after.open, cut: cut.sort() };
}
