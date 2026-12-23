# Comparison of two routers

Copperline sends ordinary nets to Freerouting 2.6.0. [Issue #69](https://github.com/Gopalzz-work/copperline/issues/69) asks if a second router, [`@tscircuit/capacity-autorouter`](https://www.npmjs.com/package/@tscircuit/capacity-autorouter) 0.0.1190, does better on the same boards.

**Decision: do not adopt the tscircuit router. Keep Freerouting.** The rule was: adopt it only if it completes more boards without more failed obligations. @@SUMMARY@@

The engine does not contain, start or need the second router. [`adapters/router-trial`](../adapters/router-trial) is a tool for developers. It needs Node.js and no Python.

## What is the same for both routers

- **Board and rules.** Copperline writes one design file and one settings file for each board, with the code in [Routing with Freerouting](freerouting.md). Freerouting reads the design file. The tool converts the same file to the input of the tscircuit router.
- **Locked objects.** Before a run, the tool removes the tracks and vias of the nets that it gives to the routers. These nets keep their tracks, and the tracks are locked: each net of a differential pair (from its name), each eighth other net with 2 to 6 pads, and each net that has a locked track in the file. No router can move this copper.
- **Time limit.** Each router has the same limit for a board. Freerouting stops itself after three quarters of it, so that it has time to save its result.
- **Session check.** `cp_ses_check` reads both sessions. It refuses, for example, a short, a small clearance, a narrow track and a changed locked track.
- **KiCad check.** KiCad 10.0.9 fills the zones and checks both boards with the rules of the project. Only errors that the board did not have before routing count.

A board is **complete** only if all of these are true:

- Copperline accepts the session, and no connection is missing.
- No copper goes over the board edge, and no locked copper changed.
- KiCad finds each net of the router connected, and no new error.

A **failed obligation** is one reason why the session check refused a session, one copper item over the edge, one changed locked item, or one new KiCad error. Missing connections are counted separately.

## How the tscircuit router gets the job

Its input format has less than a KiCad board needs. The converter does this, always in the safe direction:

| The format has no | The converter does |
| --- | --- |
| Clearance for each net class | It uses the largest clearance of the routed classes, and makes other items larger if they need more. |
| Minimum track width | A net has only a wanted width, and the router makes narrower tracks. So there is a second run, **wide**, with the largest width for all nets. |
| Layer without routing | It leaves such layers out. |
| Zone | It treats the pads in one zone as connected, and asks for the shortest missing connections. KiCad fills the zone later. |
| Shape other than a rectangle | It uses rectangles that contain the shape. |
| Partial result | None. If the router stops early, there is no session. |

The tests in [`adapters/router-trial/test`](../adapters/router-trial/test) cover these conversions.

## Results

@@RESULTS@@

## Is the converter the cause?

These tests looked for a mistake in the comparison that is unfair to the tscircuit router. They used an earlier version of this tool, on 23 December 2026.

- **Errors in its own input.** The tool compares the tracks of the router with the obstacles that the router got. @@OWN@@ So these errors do not come from the conversion or from a KiCad rule that the router did not know.
- **Easier rules.** Three boards where the router stopped without a result (StickHub, RoyalBlue54L-Feather and CM5_MINIMA_3) ran again for 50 s with the smallest clearance, with 0.1 mm clearance and no edge clearance, without locked tracks, with vias in pads, and without keepout areas. None got a result.
- **More effort.** With `effort` 3, pic_programmer had the same errors, and One-Air-Max stopped without a result after 197 s. multichannel_mixer got a result without errors in its own input. KiCad did not check that result.
- **More time.** With 900 s, the generated board 14 was complete after 255 s. The router said that board 15 was solved after 655 s, but the session check found a short.

The router gives the same result for the same input. The harness also found errors that were put in: a track that crosses other tracks gave shorts, and removed tracks gave unconnected items.

## Limits of this comparison

- The boards are examples. They are not a sample of the boards of users. The KiCad demo boards were routed by people, with vias and tracks that no autorouter would choose.
- One run for each router and board. Freerouting can give a slightly different result each time.
- Freerouting used 2 to 3 of the 4 processors. The tscircuit router uses one. The times are elapsed times, not processor times.
- jetson-agx-thor and vme-wren were left out because of their size. The microwave and RoyalBlue54L-NFC-Antenna demo boards have nothing to route.
- The routers did not get pairs, matched lengths or power copper. Copperline does not send those to a router.
- The comparison ran only on Linux.

Compare again if a later version of the tscircuit router keeps the track width and clearance of each net, and returns a partial result.

## Run it again

Install the exact versions of `package-lock.json`. No package script runs.

```sh
npm ci --ignore-scripts --prefix adapters/router-trial
cmake --build <build directory> --target copperline-router-trial
node adapters/router-trial/trial.mjs --tool <build directory>/copperline-router-trial \
  --freerouting /path/to/freerouting-cli --kicad /path/to/kicad-cli \
  --out <new directory> --seconds 300 \
  generated:11:49:2 /path/to/demos/pic_programmer/pic_programmer.kicad_pcb
```

`generated:<seed>:<parts>:<layers>` makes a board. The other arguments are KiCad 10 boards. The tool never changes them. `report.json` has all counts and times. The directory of each board has the inputs, the sessions and the routed boards.

The KiCad boards are the `demos` directory of [KiCad](https://gitlab.com/kicad/code/kicad) at commit `e432beac2668303194ba2040274f9e5efe773fc0`. This repository does not contain them.

Run the tscircuit router only on boards that you trust with its packages: it has 61 packages in its lock file, they run without isolation, and `npm audit` reports known faults in some of them.

`.github/checks/router-trial.sh` runs the Node.js tests without a router. The case `installed_router_trial` checks one saved session, and that changed sessions are refused.
