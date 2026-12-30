// Route one design file with the tscircuit autorouter.
//
//   node route.mjs <directory> <seconds> [normal|wide] [effort]
//
// <directory> has copperline.dsn and freerouting.json, the same input that Freerouting
// gets, and groups.json, the pads that are connected without a router. The program writes copperline.ses there after a complete result, and always
// prints one line of JSON. It opens no network connection and reads no other file.
import { readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { TrialError, readDesign } from "./lib/dsn.mjs";
import { toRouteJson } from "./lib/srj.mjs";
import { ownErrors } from "./lib/own.mjs";
import { sessionItems, writeSession } from "./lib/ses.mjs";

const [directory, seconds, widths = "normal", effort = "1"] = process.argv.slice(2);
const report = { router: "tscircuit", state: "failed", error: null, notes: [],
  router_ms: 0 };

function solve(Solver, problem) {
  const start = performance.now();
  const limit = Number(seconds) * 1000;
  // A cache between runs would change the time and the result.
  const solver = new Solver(problem, { effort: Number(effort), cacheProvider: null });
  // The limit is for the complete process, as for Freerouting. performance.now() is 0 at its start.
  while (!solver.solved && !solver.failed && performance.now() < limit) solver.step();
  report.router_ms = Math.round(performance.now() - start);
  if (solver.solved) return solver.getOutputSimpleRouteJson();
  report.state = solver.failed ? "failed" : "timeout";
  report.error = solver.failed ? String(solver.error).split("\n")[0].slice(0, 300) : null;
  report.phase = solver.getCurrentPhase?.() ?? null;
  return null;
}

async function main() {
  const design = readDesign(readFileSync(join(directory, "copperline.dsn"), "utf8"),
    JSON.parse(readFileSync(join(directory, "freerouting.json"), "utf8")));
  const { problem, layers, notes } = toRouteJson(design, widths === "wide",
    JSON.parse(readFileSync(join(directory, "groups.json"), "utf8")));
  report.notes = notes;
  writeFileSync(join(directory, "problem.json"), JSON.stringify(problem));
  const { AutoroutingPipelineSolver, AUTOROUTER_VERSION } =
    await import("@tscircuit/capacity-autorouter");
  report.version = AUTOROUTER_VERSION;
  const result = solve(AutoroutingPipelineSolver, problem);
  if (result === null) return;
  report.own_errors = ownErrors(problem, result.traces ?? []);
  const items = sessionItems(design, layers, result.traces ?? []);
  writeFileSync(join(directory, "copperline.ses"), writeSession(design, items));
  report.state = "solved";
}

console.log = () => {};
console.error = () => {};
try {
  await main();
} catch (error) {
  report.state = "failed";
  report.reason = error instanceof TrialError ? error.reason : "exception";
  report.error = String(error?.message ?? error).split("\n")[0].slice(0, 300);
}
process.stdout.write(`${JSON.stringify(report)}\n`);
