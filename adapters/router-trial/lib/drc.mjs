// The rules check of KiCad, after it fills the zones again.
import { spawnSync } from "node:child_process";
import { existsSync, readFileSync } from "node:fs";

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

// These checks decide about the copper of a router. A project can turn them off.
const needed = ["clearance", "shorting_items", "tracks_crossing", "unconnected_items", "hole_clearance",
  "hole_to_hole", "copper_edge_clearance", "track_width", "via_diameter", "annular_width",
  "drill_out_of_range", "items_not_allowed"];

// The project for the check: each needed check without a value is an error. KiCad has its own
// values for them, and "hole_to_hole" is then only a warning, which is not in our report. A
// value of the project stays. text is null for a board without a project.
export function checkProject(text) {
  const project = text === null ? { meta: { version: 3 } } : JSON.parse(text);
  const settings = project.board?.design_settings;
  const levels = { ...Object.fromEntries(needed.map((type) => [type, "error"])), ...settings?.rule_severities };
  return JSON.stringify({ ...project, board: { ...project.board,
    design_settings: { ...settings, rule_severities: levels } } }, null, 1);
}

// The needed checks that a project does not report as errors. Without a value, or without a
// project (null), it is not known what KiCad does: this is not an error.
export function uncheckedRules(text) {
  const levels = text === null ? {} : JSON.parse(text).board?.design_settings?.rule_severities ?? {};
  return needed.filter((type) => levels[type] !== "error");
}

// report is the JSON report of KiCad, and nets has the plain names of all nets. A report
// without one of its parts is an error, not a board without errors.
export function readReport(report, nets) {
  if (!Array.isArray(report?.violations) || !Array.isArray(report.unconnected_items)
    || typeof report.kicad_version !== "string" || !report.included_severities?.includes("error")) {
    throw new Error("The report of KiCad is not complete.");
  }
  const found = report.violations.map(({ type, items }) =>
    ({ type, key: JSON.stringify([type, ...items.map(place).sort()]) }));
  const counts = {};
  for (const { type } of found) counts[type] = (counts[type] ?? 0) + 1;
  const lists = [...Object.entries(counts), ["unconnected_items", report.unconnected_items.length]];
  const open = new Set(report.unconnected_items.flatMap((item) =>
    item.items.map((one) => netOf(one, nets))));
  const off = (report.ignored_checks ?? []).map(({ key }) => key).filter((key) => needed.includes(key));
  return { checked: true, unchecked: off, counts, found, unconnected: report.unconnected_items.length, open: [...open].sort(),
    cut: lists.filter(([type, count]) => count >= limitOf(type)).map(([type]) => type),
    version: report.kicad_version };
}

export function drcOf(kicad, board, nets) {
  const file = `${board}.drc.json`;
  const run = spawnSync(kicad, ["pcb", "drc", "--refill-zones", "--save-board", "--all-track-errors",
    "--severity-error", "--format", "json", "--output", file, board], { encoding: "utf8" });
  if (run.status !== 0) throw new Error(`KiCad cannot check ${board}: ${run.stdout}${run.stderr}`);
  const project = board.replace(/\.kicad_pcb$/, ".kicad_pro");
  const off = uncheckedRules(existsSync(project) ? readFileSync(project, "utf8") : null);
  const result = readReport(JSON.parse(readFileSync(file, "utf8")), nets);
  return { ...result, unchecked: [...new Set([...off, ...result.unchecked])].sort() };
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
  return { checked: before.checked === true && after.checked === true,
    unchecked: after.unchecked, counts, unconnected: after.unconnected, open: after.open,
    cut: cut.sort(), version: after.version };
}
