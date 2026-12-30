// Runs the tscircuit router again on one job of a comparison, with weaker rules.
// It answers one question: does a rule of the converter stop the router?
// Usage: node ablate.mjs <run directory>/<board>/tscircuit-normal <mode>[,<mode>...] [seconds]
import { readFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";
import { AutoroutingPipelineSolver } from "@tscircuit/capacity-autorouter";
import { readDesign } from "./lib/dsn.mjs";
import { ownErrors } from "./lib/own.mjs";
import { toRouteJson } from "./lib/srj.mjs";

const margins = ["defaultObstacleMargin", "minTraceToPadEdgeClearance",
  "minViaEdgeToPadEdgeClearance", "minPadEdgeToPadEdgeClearance"];
const options = { cacheProvider: null };
const modes = {
  base: () => {},
  // The smallest clearance of the routed classes, not the largest.
  loose: (problem, design) => {
    const used = design.classes.filter((item) => item.routed && item.nets.length);
    for (const key of margins) problem[key] = Math.min(...used.map((item) => item.clearance)) / 1000;
  },
  tenth: (problem) => { for (const key of margins) problem[key] = 0.1; },
  edge: (problem) => { problem.minBoardEdgeClearance = 0; },
  inpad: (problem) => { problem.allowViaInPad = true; },
  noarea: (problem) => { problem.obstacles = problem.obstacles.filter((item) => item.connectedTo.length); },
  effort3: () => { options.effort = 3; },
};

const [directory, wanted = "base", seconds = "300"] = process.argv.slice(2);
const chosen = wanted.split(",");
if (!directory || !(Number(seconds) > 0) || chosen.some((mode) => !Object.hasOwn(modes, mode))) {
  console.error(`usage: ablate.mjs <directory> <${Object.keys(modes).join("|")}>[,...] [seconds]`);
  process.exit(2);
}
const read = (name) => readFileSync(join(directory, name), "utf8");
const design = readDesign(read("copperline.dsn"), JSON.parse(read("freerouting.json")));
const { problem } = toRouteJson(design, false, JSON.parse(read("groups.json")));
for (const mode of chosen) modes[mode](problem, design);

const print = console.log;
console.log = console.error = () => {}; // The router writes to the console.
const solver = new AutoroutingPipelineSolver(problem, options);
const start = Date.now();
while (!solver.solved && !solver.failed && Date.now() - start < Number(seconds) * 1000) solver.step();
const state = solver.solved ? "solved" : solver.failed ? "failed" : "timeout";
print(JSON.stringify({ board: basename(dirname(resolve(directory))), modes: chosen, state, ms: Date.now() - start,
  error: solver.failed ? String(solver.error ?? "").slice(0, 200) : null,
  own_errors: solver.solved ? ownErrors(problem, solver.getOutputSimpleRouteJson().traces) : null }));
