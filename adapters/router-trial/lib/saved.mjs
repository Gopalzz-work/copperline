// Use a router result of an earlier run again, with the check of now. This is only correct
// when the router would get the same input: the same design file, the same settings and time,
// and for the second router the same problem. If not, the router must run again.
import { copyFileSync, existsSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { readDesign } from "./dsn.mjs";
import { freeroutingState, tscircuitState } from "./finish.mjs";
import { rewriteSession } from "./ses.mjs";
import { toRouteJson } from "./srj.mjs";

const read = (...path) => (existsSync(join(...path)) ? readFileSync(join(...path), "utf8") : null);

// The settings without the place of the result file, which is different in each run.
function settingsOf(text) {
  const settings = JSON.parse(text);
  delete settings.router.result_json;
  return JSON.stringify(settings);
}

// The input that the second router gets from the files of a job.
export function problemOf(directory, wide) {
  const design = readDesign(read(directory, "copperline.dsn"), JSON.parse(read(directory, "freerouting.json")));
  return { design, text: JSON.stringify(toRouteJson(design, wide, JSON.parse(read(directory, "groups.json"))).problem) };
}

// from is the directory of one router of an earlier run, and run is its part of the report.
// The answer is null when the result cannot be used again.
export function savedRun(from, run, directory, seconds, oldSeconds) {
  const files = ["copperline.dsn", "freerouting.json"];
  if (run === undefined || seconds !== oldSeconds || files.some((name) => read(from, name) === null)
    || read(from, files[0]) !== read(directory, files[0])
    || settingsOf(read(from, files[1])) !== settingsOf(read(directory, files[1]))) return null;
  const session = read(from, "copperline.ses");
  const facts = { exit: run.exit, ms: run.ms, seconds };
  if (run.router === "freerouting") {
    if (read(from, "result.json") === null) return null;
    for (const name of ["result.json", ...(session === null ? [] : ["copperline.ses"])]) {
      copyFileSync(join(from, name), join(directory, name));
    }
    return { router: run.router, ms: run.ms, exit: run.exit, source: "saved",
      ...freeroutingState(JSON.parse(read(from, "result.json")), facts) };
  }
  const problem = problemOf(directory, run.router === "tscircuit-wide");
  if (read(from, "problem.json") !== problem.text) return null;
  const { text, same_vias: same } = session === null ? { same_vias: 0 } : rewriteSession(problem.design, session);
  if (session !== null) writeFileSync(join(directory, "copperline.ses"), text);
  // The result of this check can be used again too.
  writeFileSync(join(directory, "problem.json"), problem.text);
  const { version, state, error, notes, router_ms: solver, own_errors: own } = run;
  return { ...tscircuitState({ version, state, error, notes, router_ms: solver, own_errors: own }, facts),
    router: run.router, ms: run.ms, exit: run.exit, source: "saved", same_vias: same };
}
