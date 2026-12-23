// Tests without a router. The design file is the fixture of the Freerouting adapter.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { parseTree, readDesign } from "../lib/dsn.mjs";
import { toRouteJson } from "../lib/srj.mjs";
import { changedLocked, sessionItems, writeSession } from "../lib/ses.mjs";
import { readSession } from "../lib/board.mjs";
import { newErrors } from "../lib/drc.mjs";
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
  const track = problem.traces.find((item) => item.connection_name === "n3");
  assert.ok(near(track.route[0].width, 0.6003));
  assert.equal(problem.traces.every((item) => item.isFixed), true);
  // The hole in the board has 0.5 mm: 0.3 mm more than all obstacles.
  assert.ok(problem.obstacles.some((item) => near(item.width, 2.6) && near(item.height, 1.6)));
});

test("a zone connects its pads, and the router gets only the other connections", () => {
  const moved = text.replace("(polygon l1 0 100", "(polygon l0 0 100");
  const { problem } = toRouteJson(readDesign(moved, settings));
  assert.deepEqual(problem.connections.map((item) => item.name), ["n0", "n2"]);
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

test("a change of locked copper is counted", () => {
  const { problem } = toRouteJson(design);
  const result = structuredClone(problem);
  assert.equal(changedLocked(problem, result), 0);
  result.traces[0].route[0].x += 0.001;
  assert.equal(changedLocked(problem, result), 2);
  result.traces.shift();
  assert.equal(changedLocked(problem, result), 1);
});

test("a result is complete only without a missing connection and a new error", () => {
  const nets = new Set(["n0"]);
  const run = { router: "x", check: { ok: true, unrouted: 0 }, locked_changed: 0 };
  const clean = { counts: {}, unconnected: 0, open: [] };
  assert.equal(judge(run, clean, nets).complete, true);
  assert.equal(judge(run, null, nets).complete, false);
  assert.equal(judge(run, { ...clean, open: ["n0"] }, nets).complete, false);
  assert.equal(judge(run, { ...clean, open: ["other"] }, nets).complete, true);
  assert.equal(judge({ ...run, locked_changed: 1 }, clean, nets).complete, false);
  assert.equal(judge({ ...run, check: { ok: true, unrouted: 1 } }, clean, nets).complete, false);
  const refused = judge({ ...run, check: { ok: false, reason: "session_width" } }, clean, nets);
  assert.deepEqual([refused.complete, refused.failed], [false, { session_width: 1 }]);
  assert.deepEqual(newErrors({ counts: { clearance: 2 } },
    { counts: { clearance: 5, tracks_crossing: 1 }, open: [], unconnected: 0 }).counts,
  { clearance: 3, tracks_crossing: 1 });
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
