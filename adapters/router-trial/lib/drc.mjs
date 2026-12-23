// The rules check of KiCad, after it fills the zones again.
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";

// These say nothing about the tracks of a router.
const other = /^(silk|courtyard|lib_|footprint|text_|missing_|extra_|net_conflict|padstack|solder_mask|isolated_copper|starved_thermal)/;

// The net in a text such as "Track [n4] on F.Cu, length 0.1 mm".
function netsOf(violation) {
  return violation.items.map(({ description }) => /\[(.*)\]/.exec(description)?.[1] ?? "?");
}

export function drcOf(kicad, board) {
  const file = `${board}.drc.json`;
  const run = spawnSync(kicad, ["pcb", "drc", "--refill-zones", "--save-board", "--all-track-errors",
    "--severity-error", "--format", "json", "--output", file, board], { encoding: "utf8" });
  if (run.status !== 0) throw new Error(`KiCad cannot check ${board}: ${run.stdout}${run.stderr}`);
  const report = JSON.parse(readFileSync(file, "utf8"));
  const counts = {};
  for (const { type } of report.violations) {
    if (!other.test(type)) counts[type] = (counts[type] ?? 0) + 1;
  }
  const open = [...new Set(report.unconnected_items.flatMap(netsOf))].sort();
  return { counts, unconnected: report.unconnected_items.length, open,
    version: report.kicad_version };
}

// The errors that the board did not have before routing.
export function newErrors(before, after) {
  const counts = {};
  for (const [type, count] of Object.entries(after.counts)) {
    const added = count - (before.counts[type] ?? 0);
    if (added > 0) counts[type] = added;
  }
  return { counts, unconnected: after.unconnected, open: after.open };
}
