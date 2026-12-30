// Compare the tscircuit autorouter with Freerouting (#69).
//
//   node trial.mjs --tool <copperline-router-trial> --freerouting <freerouting-cli>
//     --kicad <kicad-cli> --out <new directory> --seconds <limit> [--saved <run>] <board>...
//
// --saved is the directory of an earlier run. A router whose input is equal does not run
// again: its session gets a new check (lib/saved.mjs). "source" in the report says it.
//
// Each router gets the same design file and the same time. Copperline checks both
// sessions with one check, and KiCad checks both boards with the same rules.
import { spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { copyFileSync, mkdirSync, readFileSync, writeFileSync, existsSync } from "node:fs";
import { cpus, loadavg } from "node:os";
import { basename, dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { readDesign } from "./lib/dsn.mjs";
import { generatedBoard, generatedProject, readSession } from "./lib/board.mjs";
import { checkProject, drcOf, newErrors, plainName } from "./lib/drc.mjs";
import { prepareBoard, withRoutes } from "./lib/kicad.mjs";
import { freeroutingState, tscircuitState } from "./lib/finish.mjs";
import { judge, noResult, summary, totals } from "./lib/judge.mjs";
import { savedRun } from "./lib/saved.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const { values: options, positionals: boards } = parseArgs({ allowPositionals: true, options: {
  tool: { type: "string" }, freerouting: { type: "string" }, kicad: { type: "string" },
  out: { type: "string" }, saved: { type: "string" }, seconds: { type: "string", default: "60" } } });
for (const name of ["tool", "freerouting", "kicad", "out"]) {
  if (!options[name]) throw new Error(`--${name} is missing`);
}
if (boards.length === 0) throw new Error("no board");
const seconds = Number(options.seconds);
if (!(seconds >= 1 && seconds <= 7200)) throw new Error("--seconds is from 1 to 7200");
const out = resolve(options.out);
const earlier = options.saved === undefined ? null
  : JSON.parse(readFileSync(join(options.saved, "report.json"), "utf8"));
mkdirSync(out);

const shortName = (board) =>
  board.replace(/\.kicad_pcb$/, "").split("/").at(-1).replace(/[^A-Za-z0-9]+/g, "-");

function lastLine(text) {
  try {
    return JSON.parse(text.trim().split("\n").at(-1));
  } catch {
    return null;
  }
}

const hashOf = (file) => createHash("sha256").update(readFileSync(file)).digest("hex");

function readJson(file) {
  try {
    return JSON.parse(readFileSync(file, "utf8"));
  } catch {
    return null;
  }
}

function tool(...args) {
  const run = spawnSync(options.tool, args, { encoding: "utf8" });
  const answer = lastLine(run.stdout ?? "");
  // The exit code and the text must agree.
  return answer?.ok === (run.status === 0) ? answer
    : { ok: false, complete: false, reason: "tool_failed" };
}

// Java gets no options of the computer: they can change the memory or the proxy.
function cleanEnvironment() {
  const env = { ...process.env };
  for (const name of Object.keys(env)) {
    if (/^(FREEROUTING__|JAVA_TOOL_OPTIONS$|JDK_JAVA_OPTIONS$|_JAVA_OPTIONS$)/.test(name)) delete env[name];
  }
  // As the engine does: the C library reserves less memory for each thread.
  return { MALLOC_ARENA_MAX: "2", ...env };
}

function timed(program, args, cwd) {
  const start = performance.now();
  // The routers stop themselves. This is only for one that does not. A result after the
  // limit does not count (lib/finish.mjs).
  const run = spawnSync(program, args, { cwd, env: cleanEnvironment(), encoding: "utf8",
    timeout: seconds * 1000 + 30000, killSignal: "SIGKILL", maxBuffer: 1 << 28 });
  return { run, ms: Math.round(performance.now() - start) };
}

// The arguments of run_router in the engine. The network goes to a closed port.
function freerouting(directory) {
  const temporary = join(directory, "tmp");
  const file = join(directory, "result.json");
  mkdirSync(temporary);
  const { run, ms } = timed(options.freerouting, ["-de", join(directory, "copperline.dsn"),
    "-do", join(directory, "copperline.ses"), `--user_data_path=${directory}`,
    "--usage_and_diagnostic_data.disable_analytics=true", "--logging.console.level=ERROR",
    `-Djava.io.tmpdir=${temporary}`, "-XX:ReservedAddressSpaceSize=3g", "-Xmx2048m",
    "--network.proxy_url=http://127.0.0.1:9", "--network.no_proxy=localhost",
    `--router.result_json=${file}`], directory);
  const result = readJson(file);
  return { router: "freerouting", ms, exit: run.status,
    ...freeroutingState(result, { exit: run.status, ms, seconds }) };
}

function tscircuit(directory, widths) {
  const { run, ms } = timed(process.execPath,
    [join(here, "route.mjs"), directory, String(seconds), widths], directory);
  return { ...tscircuitState(lastLine(run.stdout ?? ""), { exit: run.status, ms, seconds }),
    router: `tscircuit-${widths}`, ms, exit: run.status };
}

const locked = (design) => ({ wires: design.wires.filter((item) => item.locked),
  vias: design.vias.filter((item) => item.locked) });

// The tracks that Copperline accepted. For a refused session, all its new tracks, so
// that the record has the errors that KiCad finds in them.
function tracksOf(directory) {
  const accepted = join(directory, "tracks.json");
  if (existsSync(accepted)) return JSON.parse(readFileSync(accepted, "utf8"));
  const { wires, vias } = readSession(readFileSync(join(directory, "copperline.ses"), "utf8"));
  return { wires: wires.filter((item) => !item.locked), vias: vias.filter((item) => !item.locked) };
}

// The name of each net of the design file, as KiCad writes it in a report.
function boardNets(directory, board, design) {
  if (!board.endsWith(".kicad_pcb")) return new Map([...design.nets.keys()].map((name) => [name, name]));
  const { nets } = JSON.parse(readFileSync(join(directory, "names.json"), "utf8"));
  return new Map(nets.map((name, i) => [`n${i}`, plainName(name)]));
}

// Put new tracks on the board with its locked copper.
function kicadCheck(directory, board, design, tracks) {
  const nets = boardNets(directory, board, design);
  const copper = locked(design);
  const file = join(directory, "board.kicad_pcb");
  let project = null;
  if (board.endsWith(".kicad_pcb")) {
    const text = readFileSync(board, "utf8");
    const names = JSON.parse(readFileSync(join(directory, "names.json"), "utf8"));
    const [source, rules] = [".kicad_pro", ".kicad_dru"].map((end) => board.replace(/\.kicad_pcb$/, end));
    if (existsSync(source)) project = readFileSync(source, "utf8");
    if (existsSync(rules)) copyFileSync(rules, join(directory, "board.kicad_dru"));
    writeFileSync(file, withRoutes(text, tracks, names));
  } else {
    writeFileSync(file, generatedBoard(design, {
      wires: [...copper.wires, ...tracks.wires], vias: [...copper.vias, ...tracks.vias] }));
    project = generatedProject(design);
  }
  writeFileSync(join(directory, "board.kicad_pro"), checkProject(project));
  return drcOf(options.kicad, file, new Set(nets.values()));
}

function routedNets(directory, board, design) {
  const names = boardNets(directory, board, design);
  return new Set([...design.nets.values()].filter((net) => net.class.routed && net.pins.length > 1)
    .map((net) => names.get(net.name)));
}

// The result of the earlier run, or a new route. The load says if other work could make the
// router slower.
function routeOrSaved(directory, name, route) {
  const board = basename(dirname(directory));
  const run = earlier?.results.find((item) => shortName(item.board) === board)?.runs
    ?.find((item) => item.router === name);
  const used = earlier === null ? null
    : savedRun(join(options.saved, board, name), run, directory, seconds, earlier.seconds);
  if (used !== null) return used;
  const before = loadavg()[0];
  return { ...route(directory), source: "route", load: [before, loadavg()[0]] };
}

function runRouter(board, base, name, route) {
  const directory = join(base, name);
  mkdirSync(directory);
  const job = tool("job", board, directory, String(seconds * 1000));
  if (!job.ok) throw new Error(`${board}: no job for ${name}: ${job.reason}`);
  const [first, own] = [base, directory].map((place) => hashOf(join(place, "copperline.dsn")));
  if (first !== own) throw new Error(`${board}: ${name} got a different design file`);
  const run = routeOrSaved(directory, name, route);
  let check = { ok: false, complete: false, reason: "router_no_result" };
  if (existsSync(join(directory, "copperline.ses"))) {
    check = run.finished ? tool("check", board, directory) : { ...check, reason: "router_unfinished" };
  }
  return { ...run, design: own, check, directory };
}

// The runs of one board, or the reason that no router got it. The two are the same for
// each router.
function compare(name) {
  const base = join(out, shortName(name));
  mkdirSync(base);
  const isFile = name.endsWith(".kicad_pcb");
  const board = isFile ? join(base, "prepared.kicad_pcb") : name;
  const prepared = isFile ? prepareBoard(options.kicad, name, board) : null;
  const job = tool("job", board, base, String(seconds * 1000));
  if (!job.ok) {
    process.stderr.write(`${name}: no job: ${job.reason} ${job.message}\n`);
    return { board: name, prepared, job };
  }
  const design = readDesign(readFileSync(join(base, "copperline.dsn"), "utf8"),
    JSON.parse(readFileSync(join(base, "freerouting.json"), "utf8")));
  const nets = routedNets(base, board, design);
  const before = kicadCheck(base, board, design, { wires: [], vias: [] });
  // With one width for all tracks, both runs of the second router are the same.
  const widths = new Set(design.classes.filter((item) => item.routed
    && item.nets.some((net) => design.nets.has(net))).map((item) => item.width));
  const runs = [
    runRouter(board, base, "freerouting", freerouting),
    ...(widths.size > 1 ? ["normal", "wide"] : ["normal"]).map((kind) =>
      runRouter(board, base, `tscircuit-${kind}`, (dir) => tscircuit(dir, kind))),
  ].map(({ directory, ...run }) => {
    if (noResult.includes(run.check.reason)) return judge(run, null, nets);
    return judge(run, newErrors(before, kicadCheck(directory, board, design, tracksOf(directory))), nets);
  });
  const result = { board: name, prepared, job, before: before.counts, before_cut: before.cut, runs };
  process.stderr.write(`${summary(result)}\n`);
  return result;
}

// An error of one board does not stop the others, but it is not a result. The report is
// written after each board, and "finished" says if it is whole.
const results = [];
for (const [index, name] of boards.entries()) {
  try {
    results.push(compare(name));
  } catch (error) {
    results.push({ board: name, error: String(error?.message ?? error).slice(0, 500) });
    process.stderr.write(`${name}: ERROR ${results.at(-1).error}\n`);
  }
  const report = { seconds, cpus: `${cpus().length} x ${cpus()[0].model}`, node: process.version,
    finished: index === boards.length - 1, totals: totals(results), results };
  writeFileSync(join(out, "report.json"), `${JSON.stringify(report, null, 1)}\n`);
}
process.stderr.write(`${JSON.stringify(totals(results), null, 1)}\n`);
if (results.some((item) => item.error !== undefined)) process.exitCode = 1;
