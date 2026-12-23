// Compare the tscircuit autorouter with Freerouting (#69).
//
//   node trial.mjs --tool <copperline-router-trial> --freerouting <freerouting-cli>
//     --kicad <kicad-cli> --out <new directory> --seconds <limit> <board>...
//
// Each router gets the same design file and the same time. Copperline checks both
// sessions with one check, and KiCad checks both boards with the same rules.
import { spawnSync } from "node:child_process";
import { copyFileSync, mkdirSync, readFileSync, writeFileSync, existsSync } from "node:fs";
import { cpus } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { readDesign } from "./lib/dsn.mjs";
import { generatedBoard, generatedProject, readSession } from "./lib/board.mjs";
import { drcOf, newErrors, plainName } from "./lib/drc.mjs";
import { prepareBoard, withRoutes } from "./lib/kicad.mjs";
import { judge, summary } from "./lib/judge.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const { values: options, positionals: boards } = parseArgs({ allowPositionals: true, options: {
  tool: { type: "string" }, freerouting: { type: "string" }, kicad: { type: "string" },
  out: { type: "string" }, seconds: { type: "string", default: "60" } } });
for (const name of ["tool", "freerouting", "kicad", "out"]) {
  if (!options[name]) throw new Error(`--${name} is missing`);
}
if (boards.length === 0) throw new Error("no board");
const seconds = Number(options.seconds);
const out = resolve(options.out);
mkdirSync(out);

function lastLine(text) {
  try {
    return JSON.parse(text.trim().split("\n").at(-1));
  } catch {
    return null;
  }
}

function tool(...args) {
  const run = spawnSync(options.tool, args, { encoding: "utf8" });
  return lastLine(run.stdout) ?? { ok: false, reason: "tool_failed" };
}

// Java gets no options of the computer: they can change the memory or the proxy.
function cleanEnvironment() {
  const env = { ...process.env };
  for (const name of Object.keys(env)) {
    if (/^(FREEROUTING__|JAVA_TOOL_OPTIONS$|JDK_JAVA_OPTIONS$|_JAVA_OPTIONS$)/.test(name)) delete env[name];
  }
  return env;
}

function timed(program, args, cwd) {
  const start = performance.now();
  // The routers stop themselves. This is only for one that does not.
  const run = spawnSync(program, args, { cwd, env: cleanEnvironment(), encoding: "utf8",
    timeout: seconds * 1500, killSignal: "SIGKILL", maxBuffer: 1 << 28 });
  return { run, ms: Math.round(performance.now() - start) };
}

function freerouting(directory) {
  const { run, ms } = timed(options.freerouting, ["-de", join(directory, "copperline.dsn"),
    "-do", join(directory, "copperline.ses"), `--user_data_path=${directory}`,
    "--usage_and_diagnostic_data.disable_analytics=true", "--logging.console.level=ERROR"], directory);
  const file = join(directory, "result.json");
  const result = existsSync(file) ? JSON.parse(readFileSync(file, "utf8")) : {};
  return { router: "freerouting", version: result.app_version ?? null, ms, exit: run.status,
    state: result.final_state ?? (run.error ? "killed" : "failed") };
}

function tscircuit(directory, widths) {
  const { run, ms } = timed(process.execPath,
    [join(here, "route.mjs"), directory, String(seconds), widths], directory);
  return { ...(lastLine(run.stdout ?? "") ?? { state: run.error ? "killed" : "failed" }),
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
  if (board.endsWith(".kicad_pcb")) {
    const text = readFileSync(board, "utf8");
    const names = JSON.parse(readFileSync(join(directory, "names.json"), "utf8"));
    for (const end of [".kicad_pro", ".kicad_dru"]) {
      const source = board.replace(/\.kicad_pcb$/, end);
      if (existsSync(source)) copyFileSync(source, file.replace(/\.kicad_pcb$/, end));
    }
    writeFileSync(file, withRoutes(text, tracks, names));
  } else {
    writeFileSync(file, generatedBoard(design, {
      wires: [...copper.wires, ...tracks.wires], vias: [...copper.vias, ...tracks.vias] }));
    writeFileSync(join(directory, "board.kicad_pro"), generatedProject(design));
  }
  return drcOf(options.kicad, file, new Set(nets.values()));
}

function routedNets(directory, board, design) {
  const names = boardNets(directory, board, design);
  return new Set([...design.nets.values()].filter((net) => net.class.routed && net.pins.length > 1)
    .map((net) => names.get(net.name)));
}

function runRouter(board, base, name, route) {
  const directory = join(base, name);
  mkdirSync(directory);
  const job = tool("job", board, directory, String(seconds * 1000));
  if (!job.ok) throw new Error(`${board}: no job for ${name}: ${job.reason}`);
  const run = route(directory);
  const check = existsSync(join(directory, "copperline.ses"))
    ? tool("check", board, directory) : { ok: false, reason: "router_no_result" };
  return { ...run, check, directory };
}

const results = [];
for (const name of boards) {
  const base = join(out, name.replace(/\.kicad_pcb$/, "").split("/").at(-1).replace(/[^A-Za-z0-9]+/g, "-"));
  mkdirSync(base);
  const isFile = name.endsWith(".kicad_pcb");
  const board = isFile ? join(base, "prepared.kicad_pcb") : name;
  const prepared = isFile ? prepareBoard(options.kicad, name, board) : null;
  const job = tool("job", board, base, String(seconds * 1000));
  if (!job.ok) {
    results.push({ board: name, prepared, job });
    process.stderr.write(`${name}: no job: ${job.reason} ${job.message}\n`);
    continue;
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
    if (run.check.reason === "router_no_result") return judge(run, null, nets);
    return judge(run, newErrors(before, kicadCheck(directory, board, design, tracksOf(directory))), nets);
  });
  results.push({ board: name, prepared, job, before: before.counts, runs });
  process.stderr.write(`${summary(results.at(-1))}\n`);
}
const report = { seconds, cpus: `${cpus().length} x ${cpus()[0].model}`, node: process.version, results };
writeFileSync(join(out, "report.json"), `${JSON.stringify(report, null, 1)}\n`);
