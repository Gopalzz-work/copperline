// Tests without a router. The design file is the fixture of the Freerouting adapter.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { parseTree, readDesign } from "../lib/dsn.mjs";
import { toRouteJson } from "../lib/srj.mjs";
import { rewriteSession, sessionItems, writeSession } from "../lib/ses.mjs";
import { readSession } from "../lib/board.mjs";
import { checkProject, drcOf, newErrors, plainName, readReport, uncheckedRules } from "../lib/drc.mjs";
import { freeroutingState, tscircuitState } from "../lib/finish.mjs";
import { removeTracks, reservedNets, withRoutes } from "../lib/kicad.mjs";
import { ownErrors } from "../lib/own.mjs";
import { judge, summary, totals } from "../lib/judge.mjs";
import { coverPolygon, covers, areaOf, inside, smallestRectangle } from "../lib/shapes.mjs";

const text = readFileSync(new URL("../../../fixtures/router/copperline.dsn", import.meta.url), "utf8");
const settings = { router: { hole_clearance_um: 250, hole_to_hole_um: 250,
  autorouter: { ignore_net_classes: ["k1", "k2"] } } };
const design = readDesign(text, settings);
const near = (a, b) => Math.abs(a - b) < 1e-6;

test("the design file is read completely", () => {
  assert.equal(design.pads.size, 8);
  assert.equal(design.wires.filter((wire) => wire.locked).length, 4);
  assert.equal(design.vias.filter((via) => via.locked).length, 1);
  assert.equal(design.nets.get("n3").class.routed, false);
  assert.equal(design.edgeClearance, 500);
  assert.throws(() => parseTree(text.slice(0, -4)), { reason: "invalid_design" });
  assert.throws(() => readDesign(text.replace("(unit um)", "(unit mm)"), settings),
    { reason: "invalid_design" });
});

test("the second router gets no weaker limit", () => {
  const { problem, layers, notes } = toRouteJson(design);
  assert.deepEqual(layers, ["l0", "l2"]);
  assert.deepEqual(notes, []);
  assert.equal(problem.layerCount, 2);
  assert.equal(problem.defaultObstacleMargin, 0.2);
  assert.equal(problem.minBoardEdgeClearance, 0.5);
  assert.equal(problem.minViaPadDiameter, 0.6);
  // The nets for the router only. Net n3 is a locked net.
  assert.deepEqual(problem.connections.map((item) => item.name), ["n0", "n1", "n2"]);
  // The clearance of n3 is 0.1 mm larger, so its copper is 0.1 mm larger on each side.
  const pad = problem.obstacles.find((item) => item.connectedTo.includes("n3"));
  assert.ok(near(pad.width, 1.4 * 1 + 0.2) || near(pad.height, 1.4 + 0.2));
  assert.ok(near(problem.obstacles.at(-5).height, 0.6003));
  assert.deepEqual([problem.allowViaInPad, problem.allowBlindAndBuriedVias, problem.allowJumpers],
    [false, false, false]);
  // The plated pad and the locked via are round, and no other obstacle is.
  assert.deepEqual(problem.obstacles.filter((item) => item.shape === "circle").map((item) => item.connectedTo),
    [["n0"], ["n3"]]);
  assert.throws(() => toRouteJson(readDesign(text, { router: { ...settings.router,
    autorouter: { ignore_net_classes: ["k0", "k1", "k2"] } } })), { reason: "no_nets" });
  // The hole in the board has 0.5 mm: 0.3 mm more than all obstacles.
  assert.ok(problem.obstacles.some((item) => near(item.width, 2.6) && near(item.height, 1.6)));
});

test("a layer without routing is not for the second router, also with a zone", () => {
  // Each class of the design file names each layer that has a zone.
  assert.ok(design.classes.every((item) => item.layers.includes("l1")));
  const layersOf = (source) => toRouteJson(readDesign(source, settings)).layers;
  assert.deepEqual(layersOf(text), ["l0", "l2"]);
  assert.deepEqual(layersOf(text.replace("(layer l1 (type power))", "(layer l1 (type signal))")), ["l0", "l1", "l2"]);
  assert.deepEqual(layersOf(text.replace("(layer l2 (type signal))", "(layer l2 (type power))")), ["l0"]);
  // A layer that no class for the router has is not for it either.
  assert.deepEqual(layersOf(text.replace("(layer l1 (type power))", "(layer l1 (type signal))")
    .replaceAll("(use_layer l0 l1 l2)", "(use_layer l0 l2)")), ["l0", "l2"]);
  assert.throws(() => layersOf(text.replace("(layer l1 (type power))", "(layer l1 (type mixed))")),
    { reason: "invalid_design" });
});

test("the router gets only the connections that are missing", () => {
  const names = (...joined) => toRouteJson(design, false, ...joined).problem.connections
    .map((item) => item.name);
  // The pads c0-1 and c1-5 of net n1 are connected already.
  assert.deepEqual(names({ connections: 2, groups: [0, 1, 2, 3, 4, 1, 6, 7], copper: [] }), ["n0", "n2"]);
  // A net with three pads, two of them connected: one connection from the nearest pad.
  const three = readDesign(text.replace("(net n0 (pins c0-0 c1-6))", "(net n0 (pins c0-0 c1-6 c1-5))")
    .replace("(net n1 (pins c0-1 c1-5))", "(net n1 (pins c0-1))"), settings);
  const { problem } = toRouteJson(three, false, { connections: 2, groups: [0, 1, 2, 3, 4, 5, 5, 7], copper: [] });
  assert.deepEqual(problem.connections.map((item) => [item.name,
    item.pointsToConnect.map((point) => point.pointId)]),
  [["n0_link0", ["c0-0", "c1-5"]], ["n2", ["c0-2", "c1-4"]]]);
  const refused = (joined) => assert.throws(() => names(joined), { reason: "invalid_groups" });
  refused({ connections: 2, groups: [0, 1, 2, 3, 4, 5, 6, 7], copper: [] });
  assert.throws(() => names({ connections: 3, groups: [0, 1], copper: [] }), /has no group/);
  refused({ connections: 3, groups: [0, 1, 2, 3, 4, 5, 6, 7] });
  refused({ connections: 3, copper: [] });
});

test("locked copper that is connected to no pad is a connection for the router", () => {
  const groups = [0, 1, 2, 3, 4, 5, 6, 7];
  const piece = (net, group, layer, x, y) => ({ net, group, layer, x, y });
  const made = (connections, copper, source = text) =>
    toRouteJson(readDesign(source, settings), false, { connections, groups, copper }).problem.connections;
  // Copperline counts the three nets and each separate piece of a net for the router.
  const track = [piece("n0", 20, "l0", 10000, -5000), piece("n0", 20, "l0", 12000, -5000)];
  const links = made(4, track);
  assert.deepEqual(links.map((item) => [item.name, item.pointsToConnect.map((point) => point.pointId)]),
    [["n0_link0", ["c0-0", "copper20-0"]], ["n0_link1", ["copper20-1", "c1-6"]],
      ["n1", ["c0-1", "c1-5"]], ["n2", ["c0-2", "c1-4"]]]);
  assert.deepEqual([links[1].pointsToConnect[0].x, links[1].pointsToConnect[0].y,
    links[1].pointsToConnect[0].layer], [12, -5, "top"]);
  // A via alone has one place, and it is on each layer that the router sees.
  const via = made(4, [piece("n1", 30, null, 15000, -10000)]);
  assert.deepEqual(via.filter((item) => item.name.startsWith("n1")).map((item) => item.name), ["n1"]);
  assert.deepEqual(via.find((item) => item.name === "n1").pointsToConnect.at(-1).layers, ["top", "bottom"]);
  // Two pieces are two connections, and a piece of a net that is not for the router is none.
  assert.equal(made(5, [...track, piece("n2", 40, null, 15000, -15000)]).length, 4);
  assert.equal(made(3, [piece("n3", 50, "l0", 15000, -12000)]).length, 3);
  assert.throws(() => made(3, track), { reason: "invalid_groups" });
  // The router cannot come to a layer without routing: the connection stays missing.
  const hidden = toRouteJson(design, false, { connections: 4, groups, copper: [piece("n0", 20, "l1", 10000, -5000)] });
  assert.ok(hidden.notes.includes("pad_without_routing_layer"));
  // The two pads of the net are still a connection for it.
  assert.deepEqual(hidden.problem.connections.map((item) => [item.name, item.pointsToConnect.length]),
    [["n0", 2], ["n1", 2], ["n2", 2]]);
  const ends = [piece("n0", 20, "l1", 10000, -5000), piece("n0", 20, "l1", 12000, -5000)];
  assert.deepEqual(made(4, ends).map((item) => item.name), ["n1", "n2"]);
});

test("locked copper is an obstacle of its net", () => {
  const hidden = text.replace(/\(wire \(path l0 ([\d.]+)/, "(wire (path l1 $1");
  assert.notEqual(hidden, text);
  const [open, closed] = [text, hidden].map((source) => toRouteJson(readDesign(source, settings)));
  // The board has four locked tracks and a locked via.
  const [first, , , level, via] = open.problem.obstacles.slice(-5);
  assert.deepEqual([first.layers, first.connectedTo], [["top"], ["n3"]]);
  // From x = 5.2 mm to 7 mm, with half of the width of 0.25 mm at each end.
  assert.ok(near(level.center.x, 6.1) && near(level.width, 2.05) && near(level.height, 0.25));
  assert.deepEqual([via.shape, via.layers], ["circle", ["top", "bottom"]]);
  // On a layer that the router does not see, the track closes all layers for vias.
  assert.deepEqual(closed.problem.obstacles.at(-5).layers, ["top", "bottom"]);
  assert.deepEqual([open.notes, closed.notes], [[], ["copper_on_hidden_layer"]]);
});

test("wide gives all tracks the largest width", () => {
  const two = text.replace("(class k0 n0 n1 n2", "(class k0 n0 n1").replace("(class k1 n3",
    "(class k9 n2 (circuit (use_layer l0 l2) (use_via v1)) (rule (width 500) (clearance 200)))\n    (class k1 n3");
  const board = readDesign(two, settings);
  assert.equal(toRouteJson(board).problem.minTraceWidth, 0.25);
  assert.equal(toRouteJson(board, true).problem.minTraceWidth, 0.5);
  assert.equal(toRouteJson(board).problem.minViaPadDiameter, 0.8);
});

const layers = ["l0", "l2"];
const wire = (x, y, layer, width = 0.25) => ({ route_type: "wire", x, y, layer, width });

test("a result becomes a session with the locked copper", () => {
  const traces = [{ connection_name: "n1_link0", route: [wire(25, -10, "top"),
    wire(20, -10, "top"), { route_type: "via", x: 20, y: -10, from_layer: "top",
      to_layer: "bottom" }, wire(20, -10, "bottom"), wire(6, -10.1, "bottom")] }];
  const session = readSession(writeSession(design, sessionItems(design, layers, traces)));
  assert.equal(session.wires.filter((item) => item.locked).length, 4);
  assert.deepEqual(session.wires.filter((item) => !item.locked), [
    { net: "n1", layer: "l0", width: 250, points: [{ x: 25000, y: -10000 }, { x: 20000, y: -10000 }], locked: false },
    { net: "n1", layer: "l2", width: 250, points: [{ x: 20000, y: -10000 }, { x: 6000, y: -10100 }], locked: false }]);
  assert.deepEqual(session.vias.filter((item) => !item.locked),
    [{ net: "n1", stack: "v0", x: 20000, y: -10000, locked: false }]);
});

test("a via that more than one connection uses is one via", () => {
  const via = (x, y) => ({ route_type: "via", x, y, from_layer: "top", to_layer: "bottom" });
  const path = (name, x, y) => ({ connection_name: name, route: [wire(5, y, "top"), wire(x, y, "top"), via(x, y),
    wire(x, y, "bottom"), wire(25, y, "bottom")] });
  const made = (...traces) => sessionItems(design, layers, traces);
  const added = (items) => items.vias.filter((item) => !item.locked).map((item) => [item.net, item.x, item.y]);
  // The same place, two and three times, for connections of one net.
  assert.deepEqual(added(made(path("n1_link0", 20, -10), path("n1_link1", 20, -10), path("n1", 20, -10))),
    [["n1", 200000, -100000]]);
  // A different place, also when it is only 0.1 micrometres away, or a different net: these are errors to find.
  assert.equal(added(made(path("n1_link0", 20, -10), path("n1_link1", 20.0001, -10))).length, 2);
  assert.equal(added(made(path("n1_link0", 20, -10), path("n1_link1", 20, -10.0001))).length, 2);
  assert.equal(added(made(path("n1", 20, -10), path("n0", 20, -10))).length, 2);
  // The tracks and the locked copper stay.
  const items = made(path("n1_link0", 20, -10), path("n1_link1", 20, -10));
  assert.deepEqual([items.wires.length, items.vias.filter((item) => item.locked).length], [4 + 4, 1]);
  // A saved session with the via two times becomes the session that the tool writes now.
  const now = writeSession(design, items);
  const line = /\n( *\(via v0 200000 -100000\))/.exec(now)[1];
  assert.deepEqual(rewriteSession(design, now.replace(line, `${line}\n${line}`)), { text: now, same_vias: 1 });
  assert.deepEqual(rewriteSession(design, now), { text: now, same_vias: 0 });
  // A via with other copper at the same place is not the same via.
  const other = now.replace(line, `${line}\n${line.replace("v0", "v9")}`);
  assert.deepEqual(rewriteSession(design, other), { text: other, same_vias: 0 });
});

test("an unknown part of a result is refused", () => {
  const bad = (trace) => assert.throws(() => sessionItems(design, layers, [trace]), { reason: "router_output" });
  bad({ connection_name: "n9", route: [] });
  bad({ connection_name: "n1", route: [wire(1, 1, "inner1")] });
  bad({ connection_name: "n1", route: [{ route_type: "jumper" }] });
});

const accepted = { ok: true, complete: true, unrouted: 0, outside: 0, near_vias: 0, near_rings: 0,
  custom_rules: "none" };
const run = { router: "x", finished: true, check: accepted };
const clean = { checked: true, unchecked: [], counts: {}, unconnected: 0, open: [], cut: [] };
const nets = new Set(["n0"]);
const judged = (check, drc = clean) => judge({ ...run, check: { ...accepted, ...check } }, drc, nets);

test("a result is complete only without a missing connection and a new error", () => {
  assert.deepEqual([judge(run, clean, nets).complete, judge(run, clean, nets).not_complete], [true, []]);
  assert.equal(judge(run, null, nets).complete, false);
  assert.equal(judged({}, { ...clean, open: ["n0"] }).complete, false);
  assert.equal(judged({}, { ...clean, open: ["?"] }).complete, false);
  assert.equal(judged({}, { ...clean, open: ["other"] }).complete, true);
  assert.equal(judged({}, { ...clean, cut: ["clearance"] }).complete, false);
  assert.equal(judged({}, { ...clean, unchecked: ["clearance"] }).complete, false);
  assert.deepEqual(judged({ unrouted: 1 }).not_complete, ["no_missing_connection"]);
  assert.deepEqual(judged({ outside: 2 }).failed, { copper_outside: 2 });
  assert.deepEqual([judged({ outside: 1 }).complete, judged({ outside: 1 }).failed_count], [false, 1]);
  assert.ok(judged({ ok: false, reason: "router_unfinished" }).not_complete.includes("session_accepted"));
  const refused = judged({ ok: false, complete: false, reason: "session_width" });
  assert.deepEqual([refused.complete, refused.failed], [false, { session_width: 1 }]);
  const bridge = judged({}, { ...clean, counts: { solder_mask_bridge: 2 } });
  assert.deepEqual([bridge.complete, bridge.failed], [false, { kicad_solder_mask_bridge: 2 }]);
});

test("copper that is too near for the engine is not complete, and only KiCad counts its errors", () => {
  for (const [name, condition] of [["near_vias", "no_near_hole"], ["near_rings", "no_near_ring"]]) {
    for (const count of [1, 7]) {
      const near = judged({ complete: false, [name]: count });
      assert.deepEqual([near.not_complete, near.failed_count], [["session_complete", condition], 0]);
      // Also if the answer of the engine and its numbers do not agree.
      assert.deepEqual(judged({ [name]: count }).not_complete, [condition]);
    }
  }
  // Copperline does not use custom rules, and KiCad checks them. The value must be known.
  assert.equal(judged({ custom_rules: "not_used" }).complete, true);
  assert.deepEqual(judged({ custom_rules: "unknown" }).not_complete, ["custom_rules_known"]);
  const line = { board: "b", job: { pads: 1, layers: 2, connections: 1, custom_rules: "not_used" },
    runs: ["x", "y"].map((router) => ({ ...judged({ custom_rules: "not_used" }), router })) };
  assert.equal(summary(line).split("custom rules not_used").length, 4);
  // The board had these before the route.
  assert.equal(judged({ old_rings: 3, zone_tracks: 2, by_zones: 4 }).complete, true);
});

test("a value that is missing or unknown never gives a complete board", () => {
  const without = (object, name) => Object.fromEntries(Object.entries(object).filter(([key]) => key !== name));
  for (const name of Object.keys(accepted)) {
    for (const check of [without(accepted, name), { ...accepted, [name]: null }, { ...accepted, [name]: "0" }]) {
      assert.equal(judge({ ...run, check }, clean, nets).complete, false, name);
    }
  }
  for (const name of ["checked", "unchecked", "open", "cut"]) {
    assert.equal(judge(run, without(clean, name), nets).complete, false, name);
  }
  assert.equal(judge(without(run, "check"), clean, nets).complete, false);
  assert.equal(judge(without(run, "finished"), clean, nets).complete, false);
  assert.equal(judge({ ...run, finished: false }, clean, nets).complete, false);
  // No net to examine is no complete board.
  assert.equal(judge(run, clean, new Set()).complete, false);
  // A session that nobody checked is not a failed obligation, and not complete.
  for (const reason of ["router_no_result", "router_unfinished"]) {
    const none = judge({ ...run, check: { ok: false, complete: false, reason } }, null, nets);
    assert.deepEqual([none.complete, none.failed_count], [false, 0]);
  }
});

test("a router has a result only with the exact version, a good exit and in its time", () => {
  const facts = { exit: 0, ms: 60000, seconds: 60 };
  const free = { app_version: "2.6.0", final_state: "COMPLETED", output_written: true };
  const second = { version: "0.0.1190", state: "solved" };
  assert.deepEqual(freeroutingState(free, facts), { version: "2.6.0", state: "COMPLETED", finished: true });
  assert.equal(freeroutingState({ ...free, final_state: "TIMED_OUT" }, facts).finished, true);
  assert.deepEqual(tscircuitState(second, facts), { ...second, finished: true });
  assert.equal(tscircuitState(null, facts).state, "failed");
  for (const bad of [{ exit: 1 }, { exit: null }, { ms: 60001 }, { ms: undefined }, { ms: NaN }]) {
    assert.equal(freeroutingState(free, { ...facts, ...bad }).finished, false);
    assert.equal(tscircuitState(second, { ...facts, ...bad }).finished, false);
  }
  for (const bad of [{ app_version: "2.6.1" }, { app_version: undefined }, { final_state: "CANCELLED" },
    { final_state: undefined }, { output_written: false }, { output_written: undefined }]) {
    assert.equal(freeroutingState({ ...free, ...bad }, facts).finished, false);
  }
  for (const bad of [{ version: "0.0.1191" }, { version: undefined }, { state: "timeout" }, { state: undefined }]) {
    assert.equal(tscircuitState({ ...second, ...bad }, facts).finished, false);
  }
  assert.deepEqual([freeroutingState(null, facts).finished, tscircuitState(null, facts).finished], [false, false]);
});

test("the totals count a board one time and name the boards without a result", () => {
  const of = (router, complete, failed, checked = true) =>
    ({ router, complete, failed_count: failed, kicad: checked ? { checked } : null });
  const results = [
    { board: "a", job: { ok: true }, runs: [of("freerouting", true, 0), of("tscircuit-normal", false, 3), of("tscircuit-wide", true, 0)] },
    { board: "b", job: { ok: true }, runs: [of("freerouting", false, 2), of("tscircuit-normal", true, 0), of("tscircuit-wide", true, 0)] },
    { board: "c", job: { ok: true }, runs: [of("freerouting", true, 0), of("tscircuit-normal", false, 0, false)] },
    { board: "d", job: { ok: false, reason: "board_short" } }, { board: "e", error: "x" }];
  assert.deepEqual(totals(results), { boards: 5, compared: 3, no_job: 1, errors: 1,
    freerouting: { runs: 3, results: 3, complete: 2, failed: 2 },
    tscircuit_normal: { runs: 3, results: 2, complete: 1, failed: 3 },
    tscircuit_wide: { runs: 2, results: 2, complete: 2, failed: 0 },
    tscircuit: { runs: 5, results: 4, complete: 2, failed: 3 } });
});

const item = (description, x = 0) => ({ description, pos: { x, y: 0 } });
const error = (type, ...items) => ({ type, items });
const known = new Set(["SDI/out0", "GND", "A"]);
const report = (violations, unconnected = []) =>
  readReport({ violations, unconnected_items: unconnected, kicad_version: "x", included_severities: ["error"] }, known);

test("a report without one of its parts, or without a needed check, is no pass", () => {
  const whole = { violations: [], unconnected_items: [], kicad_version: "10.0.9", included_severities: ["error"] };
  assert.deepEqual([readReport(whole, known).checked, readReport(whole, known).unchecked], [true, []]);
  for (const name of Object.keys(whole)) {
    assert.throws(() => readReport({ ...whole, [name]: undefined }, known), /not complete/, name);
  }
  assert.throws(() => readReport({ ...whole, included_severities: ["warning"] }, known), /not complete/);
  assert.throws(() => readReport(null, known), /not complete/);
  // Node.js is a program that does not know the arguments of KiCad.
  assert.throws(() => drcOf(process.execPath, "missing.kicad_pcb", known), /KiCad cannot check/);
  const off = (key) => readReport({ ...whole, ignored_checks: [{ key }] }, known).unchecked;
  assert.deepEqual([off("clearance"), off("missing_courtyard")], [["clearance"], []]);
  // A new result keeps what is missing before and after the route.
  const both = (before, after) => newErrors({ ...readReport(whole, known), ...before }, { ...readReport(whole, known), ...after });
  assert.deepEqual([both({}, {}).checked, both({ checked: false }, {}).checked, both({}, { checked: undefined }).checked],
    [true, false, false]);
  assert.deepEqual(both({}, { unchecked: ["clearance"] }).unchecked, ["clearance"]);
  const project = (levels) => JSON.stringify({ board: { design_settings: { rule_severities: levels } } });
  // A check without a value is not known to be an error: KiCad only warns about "hole_to_hole".
  for (const text of [null, "{}", project({}), project({ clearance: "error", padstack: "warning" })]) {
    assert.ok(uncheckedRules(text).includes("hole_to_hole"));
    // The project for the check turns on each one that has no value.
    assert.deepEqual(uncheckedRules(checkProject(text)), []);
  }
  assert.ok(!uncheckedRules(project({ clearance: "error" })).includes("clearance"));
  // A value of the project stays, and so does all other content.
  const own = JSON.parse(checkProject(JSON.stringify({ a: 1, board: { b: 2, design_settings: { c: 3,
    rule_severities: { clearance: "warning", shorting_items: "ignore", padstack: "ignore" } } } })));
  assert.deepEqual([own.a, own.board.b, own.board.design_settings.c, own.board.design_settings.rule_severities.padstack],
    [1, 2, 3, "ignore"]);
  assert.deepEqual(uncheckedRules(JSON.stringify(own)), ["clearance", "shorting_items"]);
});

test("each error that the board did not have is new, also if the number is the same", () => {
  const old = error("clearance", item("Pad 1 [GND]"), item("Pad 2 [A]", 1));
  const turned = error("clearance", item("Pad 2 [A]", 1), item("Pad 1 [GND]"));
  const other = error("clearance", item("Pad 1 [GND]"), item("Track [A]", 2));
  const thermal = error("starved_thermal", item("Zone [GND]"), item("Pad 1 [GND]"));
  const added = (before, after) => newErrors(report(before), report(after)).counts;
  assert.deepEqual(added([old], [turned]), {});
  assert.deepEqual(added([old], [other]), { clearance: 1 });
  assert.deepEqual(added([old], [old, old]), { clearance: 1 });
  assert.deepEqual(added([], [thermal, error("solder_mask_bridge", item("Via [A]"))]),
    { starved_thermal: 1, solder_mask_bridge: 1 });
});

test("a list that KiCad cut does not pass", () => {
  const many = (type, count) => Array.from({ length: count }, (_, i) => error(type, item("Pad", i)));
  const cut = (before, after) => newErrors(report(...before), report(...after)).cut;
  assert.deepEqual(cut([many("hole_clearance", 199)], [[]]), ["hole_clearance"]);
  assert.deepEqual(cut([many("hole_clearance", 198)], [many("clearance", 498)]), []);
  assert.deepEqual(cut([[]], [many("clearance", 499)]), ["clearance"]);
  assert.deepEqual(cut([[], many("x", 499)], [[], many("x", 498)]), []);
  assert.deepEqual(cut([[]], [[], many("x", 499)]), ["unconnected_items"]);
});

test("an open net is found by the name that KiCad writes in its report", () => {
  assert.equal(plainName("SDI{slash}out0"), "SDI/out0");
  assert.equal(plainName("{brace}slash}{other}"), "{slash}{other}");
  const { open } = report([], [error("unconnected_items", item("Pad 1 [SDI/out0] of U1 on F.Cu"),
    item("Track [no such net] on F.Cu"))]);
  assert.deepEqual(open, ["?", "SDI/out0"]);
  assert.deepEqual(judge(run, report([], [error("u", item("Pad 1 [SDI/out0] of U1"))]),
    new Set(["SDI/out0"])).open_nets, ["SDI/out0"]);
});

test("rectangles cover each point of an area", () => {
  const ring = [{ x: 0, y: 0 }, { x: 900, y: 200 }, { x: 700, y: 800 }, { x: 400, y: 300 }, { x: 100, y: 900 }];
  const strips = coverPolygon(ring, 50);
  for (let x = 5; x < 900; x += 20) {
    for (let y = 5; y < 900; y += 20) {
      const covered = strips.some((s) => Math.abs(x - s.x) <= s.width / 2 + 1e-6
        && Math.abs(y - s.y) <= s.height / 2 + 1e-6);
      assert.ok(!inside({ x, y }, ring) || covered, `${x} ${y}`);
    }
  }
  const total = strips.reduce((sum, s) => sum + s.width * s.height, 0);
  assert.ok(total < areaOf(ring) * 1.25);
  const box = smallestRectangle([{ x: 0, y: 1 }, { x: 1, y: 0 }, { x: 3, y: 2 }, { x: 2, y: 3 }]);
  assert.ok(near(box.width * box.height, 4));
});

test("a pad and an area can have a larger clearance of their own", () => {
  const board = readDesign(text
    .replace("(place c1 0 0 front 0)", "(place c1 0 0 front 0 (pin 4 (clearance_class c5000)))")
    .replace("14000 -4000))", "14000 -4000) (clearance_class c3000))"), settings);
  const { obstacles } = toRouteJson(board).problem;
  assert.equal(board.pads.get("c1-4").clearance, 500);
  // The pad is 1 mm wide, and 0.5 mm is 0.3 mm more than the clearance of the board.
  assert.ok(near(obstacles.find((item) => item.center.x === 25 && item.center.y === -5).width, 1.6));
  assert.ok(near(obstacles.find((item) => item.center.x === 15 && item.center.y === -5).width, 2.2));
  assert.throws(() => readDesign(text.replace("(clearance_class edge)", "(clearance_class other)"),
    settings), { reason: "invalid_design" });
});

test("the area around the hole of a pad does not stop or change the track to this pad", () => {
  // As Copperline writes it: only for vias, at the place of the pad or the locked via.
  // The nets of the obstacle that the area adds.
  const obstacles = (source) => toRouteJson(readDesign(source, settings)).problem.obstacles
    .map(({ obstacleId, ...item }) => JSON.stringify(item));
  const areas = (place, size, kind = "via_keepout", source = text, layer = "l0") => {
    const before = new Set(obstacles(source));
    return obstacles(source.replace("(keepout a0", `(${kind} a7 (circle ${layer} ${size} ${place}))\n    (keepout a0`))
      .filter((item) => !before.has(item)).map((item) => JSON.parse(item).connectedTo);
  };
  const [via] = design.vias.map((item) => `${item.x} ${item.y}`);
  // Pad c1-6 is a disc of 1.5 mm, c0-0 a square of 1 mm and the locked via a disc of 0.8 mm.
  // Pad c0-3 is 1.4 mm wide and 0.8 mm high.
  for (const [place, size, net] of [["25000 -15000", 1500, "n0"], ["5000 -5000", 1000, "n0"], [via, 800, "n3"],
    ["7000.5 -12000", 800, "n3"]]) {
    assert.deepEqual(areas(place, 1), []);
    assert.deepEqual(areas(place, size), [], `${place}: the copper covers the area`);
    assert.deepEqual(areas(place, size - 1), [], `${place}: the copper covers the area`);
    assert.deepEqual(areas(place, size + 1), [[net]], `${place}: the area is larger`);
  }
  // Copper on a different layer covers nothing.
  assert.deepEqual(areas("5000 -5000", 300, "via_keepout", text, "l2"), [["n0"]]);
  // Not at a pad, or closed for tracks too: no net can use it.
  assert.deepEqual(areas("25000.1 -15000", 500), [[]]);
  assert.deepEqual(areas("25000 -15000", 500, "keepout"), [[]]);
  assert.deepEqual(areas("25000 -15000", 500, "wire_keepout"), [[]]);
  // A larger area at a pad without a net is closed for all.
  const free = text.replace("(net n0 (pins c0-0 c1-6))", "(net n0 (pins c0-0))");
  assert.deepEqual(areas("25000 -15000", 1600, "via_keepout", free), [[]]);
});

const square = (x, y, half, layer = "l0") => ({ kind: "polygon", layer,
  points: [[-half, -half], [half, -half], [half, half], [-half, half]].map(([a, b]) => ({ x: x + a, y: y + b })) });
const disc = (x, y, size, layer = "l0") => ({ kind: "circle", layer, center: { x, y }, size });

test("a shape covers another one only when it has all of it", () => {
  const corners = (...points) => ({ kind: "polygon", points: points.map(([x, y]) => ({ x, y })) });
  const u = corners([0, 0], [30, 0], [30, 30], [20, 30], [20, 10], [10, 10], [10, 30], [0, 30]);
  const slanted = corners([0, 0], [100, 33.3], [100, 100], [0, 100]);
  const box = (x1, y1, x2, y2) => corners([x1, y1], [x2, y1], [x2, y2], [x1, y2]);
  for (const [shape, other, answer] of [
    [square(0, 0, 10), square(0, 0, 5), true], [square(0, 0, 5), square(0, 0, 10), false],
    [square(0, 0, 10), square(5, 0, 5), true], [square(0, 0, 10), square(5.1, 0, 5), false],
    [square(0, 0, 10), square(0, 0, 10), true], [square(0, 0, 10), square(40, 0, 5), false],
    [square(0, 0, 10), disc(0, 0, 20), true], [square(0, 0, 10), disc(1, 0, 20), false],
    [disc(0, 0, 20), square(0, 0, 7), true], [disc(0, 0, 20), square(0, 0, 7.2), false],
    [disc(0, 0, 20), disc(5, 0, 10), true], [disc(0, 0, 20), disc(5.1, 0, 10), false],
    // The corners are in the copper, but the opening of the U is not.
    [u, box(1, 11, 29, 20), false], [u, box(1, 1, 29, 9), true], [u, box(0, 12, 30, 28), false], [u, box(1, 1, 9, 29), true],
    [u, box(5, 5, 25, 25), false],
    // Corners at the edge: exactly on the disc, and only some of them in the copper.
    [disc(0, 0, 50), box(-15, -20, 15, 20), true], [disc(0, 0, 50), box(-15, -20, 16, 20), false],
    [square(0, 0, 10), box(10, -10, 20, 10), false],
    [corners([0, 0], [30, 0], [30, 30], [15, 15], [0, 30]), corners([0, 30], [30, 30], [15, 5]), false],
    // The rounding of a corner on a slanted edge is no error, but more is.
    [slanted, corners([50, 16.6], [100, 33.3], [100, 100]), true],
    [slanted, corners([50, 16.5], [100, 33.3], [100, 100]), false]]) {
    assert.equal(covers(shape, other), answer, JSON.stringify([shape, other]));
  }
});

test("a small shape in the copper of its pad is not for the router", () => {
  // Pad c0-0 is a square of 1 mm at 5, -5 mm. The router makes its tracks as narrow as the smallest shape.
  const sizes = (...shapes) => {
    const lines = shapes.map((s) => ` (shape (${s.kind === "circle" ? `circle ${s.layer} ${s.size} ${s.center.x} ${s.center.y}`
      : `polygon ${s.layer} 0 ${s.points.map((p) => `${p.x} ${p.y}`).join(" ")}`}))`).join("");
    const source = text.replace(/\(padstack p0 \(shape \(polygon[^)]*\)\)/, () => `(padstack p0${lines}`);
    assert.notEqual(source, text);
    return toRouteJson(readDesign(source, settings)).problem.obstacles
      .filter((item) => item.connectedTo.includes("n0") && item.center.x < 10).map((item) => [item.width, item.layers.join(" ")]);
  };
  const pad = square(0, 0, 500);
  const [only] = sizes(pad);
  assert.deepEqual(only, [1, "top"]);
  for (const small of [disc(0, 0, 10), square(100, 0, 150), square(350, 0, 150), square(0, 0, 500)]) {
    assert.deepEqual([sizes(pad, small), sizes(small, pad)], [[only], [only]]);
  }
  // A part outside the copper is copper that the router must know, and so is a shape on another layer.
  assert.deepEqual(sizes(pad, square(400, 0, 150)), [only, [0.3, "top"]]);
  assert.deepEqual(sizes(pad, disc(0, 0, 10, "l2")), [only, [0.01, "bottom"]]);
});

test("copper and areas that the router cannot see close more, not less", () => {
  // The only shape of pad c0-0 is now on the layer without routing. So no via can hit it.
  const inner = readDesign(text.replace("(padstack p0 (shape (polygon l0", "(padstack p0 (shape (polygon l1"), settings);
  const pad = (from) => toRouteJson(from).problem.obstacles.find((item) => item.center.x === 5 && item.center.y === -5);
  assert.deepEqual([pad(design).layers, pad(inner).layers], [["top"], ["top", "bottom"]]);
  for (const [kind, notes] of [["keepout", []], ["wire_keepout", ["area_closed_for_both"]],
    ["via_keepout", ["area_closed_for_both"]]]) {
    assert.deepEqual(toRouteJson(readDesign(text.replace("(keepout a0", `(${kind} a0`), settings)).notes, notes);
  }
});

test("an area over a pad closes the layer of the area for the pad", () => {
  const over = text.replace("(keepout a0 (polygon l0 0 14000 -4000 16000 -4000 16000 -6000 14000 -6000 14000 -4000))",
    "(keepout a0 (polygon l0 0 24000 -14000 26000 -14000 26000 -16000 24000 -16000 24000 -14000))");
  const point = (source) => toRouteJson(readDesign(source, settings)).problem.connections[0]
    .pointsToConnect.find((item) => item.pointId === "c1-6");
  assert.deepEqual(point(text).layers, ["top", "bottom"]);
  assert.equal(point(over).layer, "bottom");
});

const kicad = `(kicad_pcb
\t(footprint "a)b" (pad "1" smd rect (net "GND")) (pad "2" smd rect (net "/D+")) (pad "3" smd rect (net "A")))
\t(footprint "c" (pad "1" smd rect (net "GND")) (pad "2" smd rect (net "/D+")) (pad "3" smd rect (net "A"))
\t\t(pad "4" smd rect (net "/D-")) (pad "5" smd rect (net "/D-")) (pad "6" smd rect (net "B")) (pad "7" smd rect (net "B")))
\t(segment (start 0 0) (end 1 0) (width 0.2) (layer "F.Cu") (net "GND"))
\t(segment (start 0 1) (end 1 1) (width 0.2) (locked yes) (layer "F.Cu") (net "GND"))
\t(segment (start 0 2) (end 1 2) (width 0.2) (layer "F.Cu") (net "/D+"))
\t(via (at 5 5) (size 0.6) (drill 0.3) (layers "F.Cu" "B.Cu") (net "B"))
)
`;

test("only unlocked tracks of the nets for the routers are removed", () => {
  const { text: left, reserved, removed } = removeTracks(kicad);
  // The pair, and the first of each eight small nets.
  assert.deepEqual(reserved, ["/D+", "/D-", "A"]);
  assert.equal(removed, 2);
  assert.ok(left.includes("(start 0 1)") && left.includes("(start 0 2)"));
  assert.ok(!left.includes("(start 0 0)") && !left.includes("(via"));
  assert.deepEqual([...reservedNets(new Map([["X_P", 2], ["X_N", 2], ["P", 1]]))], ["X_P", "X_N"]);
});

test("new tracks go to the place of the board", () => {
  const names = { origin: [100000000, 50000000], layers: ["F.Cu", "B.Cu"], nets: ["GND"],
    vias: [{ size: 600000, drill: 300000 }] };
  const out = withRoutes(kicad, { vias: [{ net: "n0", stack: "v0", x: 1000, y: 2000 }],
    wires: [{ net: "n0", layer: "l1", width: 250, points: [{ x: 0, y: 0 }, { x: 1000.1, y: 2000 }] }] }, names);
  assert.ok(out.includes('(segment (start 100 50) (end 101.0001 48) (width 0.25) (layer "B.Cu") (net "GND"))'));
  assert.ok(out.includes('(via (at 101 48) (size 0.6) (drill 0.3) (layers "F.Cu" "B.Cu") (net "GND"))'));
  assert.ok(out.endsWith(")\n)\n"));
});

test("errors of the router against its own input are counted", () => {
  const box = (x, net) => ({ center: { x, y: 0 }, width: 1, height: 1, layers: ["top"], connectedTo: net });
  const problem = { defaultObstacleMargin: 0.2, obstacles: [box(0, ["n2"]), box(3, [])] };
  const errors = (y, name = "n1") => ownErrors(problem, [{ connection_name: name,
    route: [wire(-2, y, "top"), wire(1, y, "top")] }]);
  assert.deepEqual(errors(0.9), { overlaps: 0, too_near: 0 });
  assert.deepEqual(errors(0.7), { overlaps: 0, too_near: 1 });
  assert.deepEqual(errors(0.3), { overlaps: 1, too_near: 0 });
  assert.deepEqual(errors(0.3, "n2_0"), { overlaps: 0, too_near: 0 });
  // A rotated box reaches farther: its corner is at 0.707 mm.
  problem.obstacles[0].ccwRotationDegrees = 45;
  assert.deepEqual(errors(0.7), { overlaps: 1, too_near: 0 });
});
