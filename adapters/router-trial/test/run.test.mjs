// The complete run of trial.mjs with programs that only play their parts. The second router
// is the real route.mjs without its package, so it fails: that is a result too.
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { chmodSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import { fileURLToPath } from "node:url";
import { checkProject, drcOf } from "../lib/drc.mjs";
import { problemOf, savedRun } from "../lib/saved.mjs";

const here = (path) => fileURLToPath(new URL(path, import.meta.url));
// Windows does not start a script as a program.
const skip = process.platform === "win32" ? "the scripts need a POSIX system" : false;
const design = readFileSync(here("../../../fixtures/router/copperline.dsn"), "utf8");
const settings = { router: { hole_clearance_um: 250, hole_to_hole_um: 250,
  autorouter: { ignore_net_classes: ["k1", "k2"] } } };
const good = { ok: true, complete: true, unrouted: 0, outside: 0, near_vias: 0, near_rings: 0,
  custom_rules: "none" };

// The name of the board says what goes wrong: "generated:<fault>".
const copperline = `
const [mode, board, directory] = process.argv.slice(2);
const say = (value, code = 0) => { console.log(JSON.stringify(value)); process.exitCode = code; };
if (mode === "job") {
  if (board.includes("short")) say({ ok: false, reason: "board_short", message: "x" }, 1);
  else {
    const other = board.includes("design") && directory.endsWith("freerouting") ? " " : "";
    fs.writeFileSync(directory + "/copperline.dsn", ${JSON.stringify(design)} + other);
    fs.writeFileSync(directory + "/freerouting.json", ${JSON.stringify(JSON.stringify(settings))});
    fs.writeFileSync(directory + "/groups.json", JSON.stringify({ connections: 3, groups: [0, 1, 2, 3, 4, 5, 6, 7], copper: [] }));
    say({ ok: true, pads: 8, layers: 3, connections: 3 });
  }
} else {
  fs.writeFileSync(directory + "/tracks.json", JSON.stringify({ wires: [], vias: [] }));
  say(board.includes("near") ? { ...${JSON.stringify(good)}, complete: false, near_vias: 1 } : ${JSON.stringify(good)},
    board.includes("exit") ? 1 : 0);
}`;
const freerouting = `
const directory = process.argv[process.argv.indexOf("-de") + 1].replace(/.copperline.dsn$/, "");
const result = process.argv.find((item) => item.startsWith("--router.result_json=")).split("=")[1];
if (!process.argv.includes("--network.proxy_url=http://127.0.0.1:9") || process.env._JAVA_OPTIONS) process.exit(3);
fs.writeFileSync(directory + "/copperline.ses", "(session)");
fs.writeFileSync(result, JSON.stringify({ app_version: directory.includes("version") ? "2.5.0" : "2.6.0",
  final_state: "COMPLETED", output_written: true }));
if (directory.includes("crash")) process.exit(1);`;
const kicad = `
const out = process.argv[process.argv.indexOf("--output") + 1];
if (out.includes("kicad-fails") && out.includes("freerouting")) process.exit(2);
fs.writeFileSync(out, JSON.stringify({ kicad_version: "10.0.9", included_severities: ["error"], ignored_checks: [],
  violations: out.includes("error") && out.includes("freerouting") ? [{ type: "clearance", items: [] }] : [],
  unconnected_items: [] }));`;

function programs(directory) {
  const make = (name, text) => {
    const path = join(directory, name);
    writeFileSync(path, `#!${process.execPath}\nconst fs = require("node:fs");${text}\n`);
    chmodSync(path, 0o755);
    return path;
  };
  return { tool: make("tool.cjs", copperline), freerouting: make("freerouting.cjs", freerouting),
    kicad: make("kicad.cjs", kicad) };
}

function inDirectory(work) {
  const directory = mkdtempSync(join(tmpdir(), "router-trial-"));
  try {
    return work(directory, programs(directory));
  } finally {
    rmSync(directory, { recursive: true });
  }
}

test("only a whole chain of good answers gives a complete board", { skip }, () => inDirectory((directory, made) => {
  const boards = ["good", "near", "exit", "version", "crash", "error", "design", "short", "kicad-fails", "last"];
  const out = join(directory, "out");
  const run = spawnSync(process.execPath, [here("../trial.mjs"), "--tool", made.tool, "--freerouting", made.freerouting,
    "--kicad", made.kicad, "--out", out, "--seconds", "20", ...boards.map((name) => `generated:${name}`)],
  { encoding: "utf8", env: { ...process.env, _JAVA_OPTIONS: "-Xmx1m" } });
  const report = JSON.parse(readFileSync(join(out, "report.json"), "utf8"));
  assert.deepEqual([report.finished, report.results.length], [true, boards.length]);
  const result = (name) => report.results[boards.indexOf(name)];
  const first = (name) => result(name).runs.find((item) => item.router === "freerouting");
  assert.deepEqual(boards.filter((name) => result(name).runs && first(name).complete), ["good", "last"]);
  assert.deepEqual(first("near").not_complete, ["session_complete", "no_near_hole"]);
  // The text says "ok", and the program says that it failed.
  assert.equal(first("exit").check.reason, "tool_failed");
  assert.deepEqual([first("version").check.reason, first("crash").check.reason], ["router_unfinished", "router_unfinished"]);
  assert.deepEqual([first("version").kicad, first("version").failed_count], [null, 0]);
  assert.deepEqual(first("error").failed, { kicad_clearance: 1 });
  assert.equal(result("short").job.reason, "board_short");
  assert.match(result("design").error, /different design file/);
  assert.match(result("kicad-fails").error, /KiCad cannot check/);
  // One board with an error is not a good run, also when the other boards are.
  assert.equal(run.status, 1, run.stderr);
  // The package of the second router can be there or not, so its answer is not examined here.
  assert.ok(report.results.filter((item) => item.runs).every((item) => item.runs.length === 2));
  const { compared, no_job: refused, errors } = report.totals;
  assert.deepEqual([compared, refused, errors, report.totals.freerouting.complete], [7, 1, 2, 2]);
  assert.ok(existsSync(join(out, "generated-good", "freerouting", "tmp")));
}));

test("a saved result gets a new check only when the input is equal", { skip }, () => inDirectory((directory, made) => {
  const trial = (out, tools, ...more) => {
    const run = spawnSync(process.execPath, [here("../trial.mjs"), "--tool", made.tool, "--freerouting", tools,
      "--kicad", made.kicad, "--out", join(directory, out), ...more], { encoding: "utf8" });
    return { run, report: JSON.parse(readFileSync(join(directory, out, "report.json"), "utf8")) };
  };
  const names = ["generated:good", "generated:crash"];
  const first = trial("a", made.freerouting, "--seconds", "20", ...names).report;
  assert.ok(first.results.every((item) => item.runs.every((one) => one.source === "route" && one.load.length === 2)));
  // A program that always fails: only the saved result can be complete.
  const again = (out, seconds = "20") =>
    trial(out, "/bin/false", "--saved", join(directory, "a"), "--seconds", seconds, ...names).report.results;
  const [good, crash] = again("b").map((item) => item.runs[0]);
  assert.deepEqual([good.source, good.complete, good.ms], ["saved", true, first.results[0].runs[0].ms]);
  // A bad exit code stays bad.
  assert.deepEqual([crash.source, crash.exit, crash.complete], ["saved", 1, false]);
  // With another time limit, the routers must run.
  assert.deepEqual(again("c", "21").map((item) => [item.runs[0].source, item.runs[0].complete]), [["route", false], ["route", false]]);
}));

test("each input of a router decides if its saved result is used", () => {
  const directory = mkdtempSync(join(tmpdir(), "router-trial-"));
  try {
    const [from, to] = ["from", "to"].map((name) => join(directory, name));
    const fill = (place, changes = {}) => {
      rmSync(place, { recursive: true, force: true });
      mkdirSync(place);
      const files = { "copperline.dsn": design, "freerouting.json": JSON.stringify({ router: { ...settings.router, result_json: place } }),
        "groups.json": JSON.stringify({ connections: 3, groups: [0, 1, 2, 3, 4, 5, 6, 7], copper: [] }), ...changes };
      for (const [name, text] of Object.entries(files)) if (text !== null) writeFileSync(join(place, name), text);
    };
    const result = JSON.stringify({ app_version: "2.6.0", final_state: "COMPLETED", output_written: true });
    const free = { router: "freerouting", ms: 5, exit: 0 };
    const second = { router: "tscircuit-normal", ms: 5, exit: 0, version: "0.0.1190", state: "solved" };
    fill(to);
    const { text: problem } = problemOf(to, false);
    const use = (run, changes, target = {}, times = [20, 20]) => {
      fill(from, { "result.json": result, "copperline.ses": "(session)", "problem.json": problem, ...changes });
      fill(to, target);
      return savedRun(from, run, to, ...times);
    };
    assert.deepEqual([use(free).finished, use(free).source], [true, "saved"]);
    assert.equal(readFileSync(join(to, "copperline.ses"), "utf8"), "(session)");
    const session = readFileSync(here("../../../fixtures/router/freerouting-2.6.0.ses"), "utf8");
    assert.equal(use(second, { "copperline.ses": session }).finished, true);
    assert.ok(existsSync(join(to, "copperline.ses")));
    // The directory of the check has all inputs, so that a later run can use it again.
    assert.equal(readFileSync(join(to, "problem.json"), "utf8"), problem);
    // No session is a result too, but not a finished one.
    assert.deepEqual([use({ ...second, state: "timeout" }, { "copperline.ses": null }).finished, existsSync(join(to, "copperline.ses"))], [false, false]);
    for (const run of [free, second]) {
      const other = design.replace("(net n0", "(net  n0");
      assert.equal(use(run, { "copperline.ses": null }, { "copperline.dsn": other }), null);
      assert.equal(use(run, { "copperline.ses": null }, { "freerouting.json": JSON.stringify({ router: { hole_clearance_um: 1 } }) }), null);
      assert.equal(use(run, { "copperline.ses": null }, {}, [20, 21]), null);
      assert.equal(use(run, { "copperline.dsn": null }), null);
      assert.equal(use(run, { "freerouting.json": null }), null);
    }
    assert.equal(use(undefined), null);
    assert.equal(use(free, { "result.json": null }), null);
    // The converter of now makes a different problem, or the old one is not there. "wide" has its own.
    assert.equal(use(second, { "copperline.ses": null, "problem.json": problem.replace("0.25", "0.26") }), null);
    assert.equal(use(second, { "copperline.ses": null, "problem.json": null }), null);
    assert.equal(use(second, { "copperline.ses": null }, { "groups.json": JSON.stringify({ connections: 2, groups: [0, 1, 2, 3, 4, 1, 6, 7], copper: [] }) }), null);
    // With class k1, the board has two widths.
    const widths = { "freerouting.json": JSON.stringify({ router: { ...settings.router, autorouter: { ignore_net_classes: ["k2"] } } }),
      "groups.json": null };
    fill(to, widths);
    const [normal, wide] = [false, true].map((is) => problemOf(to, is).text);
    assert.notEqual(wide, normal);
    for (const [router, own, other] of [["tscircuit-normal", normal, wide], ["tscircuit-wide", wide, normal]]) {
      const saved = (text) => use({ ...second, router }, { ...widths, "copperline.ses": session, "problem.json": text }, widths);
      assert.deepEqual([saved(own).finished, saved(other)], [true, null]);
    }
    assert.equal(use({ ...second, exit: 1 }, { "copperline.ses": session }).finished, false);
  } finally {
    rmSync(directory, { recursive: true });
  }
});

test("the check of KiCad looks at the rules of the project", { skip }, () => inDirectory((directory, made) => {
  const board = join(directory, "a.kicad_pcb");
  const checked = (text) => {
    if (text !== null) writeFileSync(join(directory, "a.kicad_pro"), text);
    return drcOf(made.kicad, board, new Set()).unchecked;
  };
  assert.ok(checked(null).includes("hole_to_hole"));
  assert.ok(checked("{}").includes("hole_to_hole"));
  assert.deepEqual(checked(checkProject("{}")), []);
  assert.deepEqual(checked(checkProject('{"board":{"design_settings":{"rule_severities":{"clearance":"warning"}}}}')), ["clearance"]);
  assert.throws(() => checked("{"), SyntaxError);
}));
