// Tests without a router. The design file is the fixture of the Freerouting adapter.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { parseTree, readDesign } from "../lib/dsn.mjs";
import { toRouteJson } from "../lib/srj.mjs";
import { sessionItems, writeSession } from "../lib/ses.mjs";
import { readSession } from "../lib/board.mjs";
import { newErrors, plainName, readReport } from "../lib/drc.mjs";
import { removeTracks, reservedNets, withRoutes } from "../lib/kicad.mjs";
import { ownErrors } from "../lib/own.mjs";
import { judge } from "../lib/judge.mjs";
import { coverPolygon, areaOf, inside, smallestRectangle } from "../lib/shapes.mjs";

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
  assert.deepEqual(names({ connections: 2, groups: [0, 1, 2, 3, 4, 1, 6, 7] }), ["n0", "n2"]);
  // A net with three pads, two of them connected: one connection from the nearest pad.
  const three = readDesign(text.replace("(net n0 (pins c0-0 c1-6))", "(net n0 (pins c0-0 c1-6 c1-5))")
    .replace("(net n1 (pins c0-1 c1-5))", "(net n1 (pins c0-1))"), settings);
  const { problem } = toRouteJson(three, false, { connections: 2, groups: [0, 1, 2, 3, 4, 5, 5, 7] });
  assert.deepEqual(problem.connections.map((item) => [item.name,
    item.pointsToConnect.map((point) => point.pointId)]),
  [["n0_link0", ["c0-0", "c1-5"]], ["n2", ["c0-2", "c1-4"]]]);
  assert.throws(() => names({ connections: 2, groups: [0, 1, 2, 3, 4, 5, 6, 7] }), { reason: "invalid_groups" });
  assert.throws(() => names({ connections: 3, groups: [0, 1] }), { reason: "invalid_groups" });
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

test("an unknown part of a result is refused", () => {
  const bad = (trace) => assert.throws(() => sessionItems(design, layers, [trace]), { reason: "router_output" });
  bad({ connection_name: "n9", route: [] });
  bad({ connection_name: "n1", route: [wire(1, 1, "inner1")] });
  bad({ connection_name: "n1", route: [{ route_type: "jumper" }] });
});

test("a result is complete only without a missing connection and a new error", () => {
  const nets = new Set(["n0"]);
  const run = { router: "x", check: { ok: true, unrouted: 0 } };
  const clean = { counts: {}, unconnected: 0, open: [], cut: [] };
  assert.equal(judge(run, clean, nets).complete, true);
  assert.equal(judge(run, null, nets).complete, false);
  assert.equal(judge(run, { ...clean, open: ["n0"] }, nets).complete, false);
  assert.equal(judge(run, { ...clean, open: ["other"] }, nets).complete, true);
  assert.equal(judge({ ...run, check: { ok: true, unrouted: 1 } }, clean, nets).complete, false);
  assert.equal(judge({ ...run, check: { ok: true, unrouted: 0, outside: 2 } }, clean, nets).complete, false);
  const refused = judge({ ...run, check: { ok: false, reason: "session_width" } }, clean, nets);
  assert.deepEqual([refused.complete, refused.failed], [false, { session_width: 1 }]);
  assert.equal(judge(run, { ...clean, cut: ["clearance"] }, nets).complete, false);
  assert.deepEqual(judge(run, { ...clean, counts: { solder_mask_bridge: 2 } }, nets).failed,
    { kicad_solder_mask_bridge: 2 });
});

const item = (description, x = 0) => ({ description, pos: { x, y: 0 } });
const error = (type, ...items) => ({ type, items });
const known = new Set(["SDI/out0", "GND", "A"]);
const report = (violations, unconnected = []) =>
  readReport({ violations, unconnected_items: unconnected, kicad_version: "x" }, known);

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
  const run = { router: "x", check: { ok: true, unrouted: 0 } };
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
