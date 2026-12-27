# Comparison of two routers

Copperline sends ordinary nets to Freerouting 2.6.0. [Issue #69](https://github.com/Gopalzz-work/copperline/issues/69) asks if a second router, [`@tscircuit/capacity-autorouter`](https://www.npmjs.com/package/@tscircuit/capacity-autorouter) 0.0.1190, does better on the same boards.

**Decision: do not adopt the tscircuit router. Keep Freerouting.** The rule was: adopt it only if it completes more boards without more failed obligations. Freerouting completed 12 of 22 boards. The tscircuit router completed 10, with the better of its two runs for each board. It completed no board that Freerouting did not complete.

The engine does not contain, start or need the second router. [`adapters/router-trial`](../adapters/router-trial) is a tool for developers. It needs Node.js and no Python.

## What is the same for both routers

- **Board and rules.** Copperline writes one design file and one settings file for each board, with the code in [Routing with Freerouting](freerouting.md). Freerouting reads the design file. The tool converts the same file to the input of the tscircuit router.
- **Locked objects.** Before a run, the tool removes the tracks and vias of the nets that it gives to the routers. Some nets are not for the routers and keep all their tracks: each net of a differential pair (from its name), and each eighth other net with 2 to 6 pads. A track that is locked in the file also stays. No router can move this copper.
- **Time limit.** Each router has the same limit for a board, for its complete process. A result after the limit does not count. Freerouting stops itself after three quarters of it, so that it has time to save its result.
- **Finished router.** A session is used only when the router has the exact version, a good exit code and a written result. Freerouting gets the arguments of the engine, also those that send its network requests to a closed port.
- **Session check.** `cp_ses_check` reads both sessions. It refuses, for example, a short, a narrow track, a track in a closed area and a changed locked track. It knows only two distances: the holes of new vias (`near_vias`) and copper that KiCad brings back (`near_rings`). KiCad checks all others.
- **Boards that no router gets.** Before the route, the tool asks the same questions as the engine. A board with a short circuit (`board_short`), without a missing connection or with too much work is refused for both routers. No board of this comparison is refused.
- **Custom rules.** Copperline and the routers do not use the custom rules of a project (`.kicad_dru`). The tool reads the file and shows `custom_rules` for both routers: `none`, or `not_used` when the project has some. An unknown value is never a complete board. KiCad gets the file with each board and checks the rules.
- **KiCad check.** KiCad 10.0.9 always fills the zones again, and checks both boards with the rules of the project. Each error counts that the board did not have before routing. The type and the objects of an error are compared, not the number of errors.

A board is **complete** only if all of these are true. A value that is missing or unknown counts as "not true", and `not_complete` in the report names each condition that is not true:

- The router finished in its time.
- Copperline accepts the session, and `cp_ses_complete` says that it is complete. This is the rule of the engine for `CP_ROUTER_COMPLETE`: no connection is missing, no copper goes over the board edge, and `near_vias` and `near_rings` are 0.
- KiCad filled the zones again and checked the board with each rule for copper turned on.
- KiCad finds each net of the router connected, and no new error.
- KiCad did not cut a list of errors. It stops at 199 or 499 errors of one type without a message.

A **failed obligation** is one reason why the session check refused a session, one copper item over the edge, or one new KiCad error. The session check stops at its first reason, so it adds at most one. Missing connections, `near_vias` and `near_rings` are counted separately. A router that returns no result has no failed obligations, so this number is useful only together with the completed boards.

## How the tscircuit router gets the job

Its input format has less than a KiCad board needs. The converter never gives it a weaker rule than Freerouting gets. So the rules for the tscircuit router are often stricter, and this is a disadvantage for it:

| The format has no | The converter does |
| --- | --- |
| Clearance for each net class | It uses the largest clearance of the routed classes, and makes other items larger if they need more. |
| Minimum track width | A net has only a wanted width, and the router makes narrower tracks. So there is a second run, **wide**, with the largest width for all nets. |
| Layer without routing | It leaves such layers out, also when a class names the layer because it has a zone. A closed area or a locked track on such a layer closes all other layers too, because each via goes through the board. |
| Area that is closed only for tracks or only for vias | It closes the area for both. There is one exception, the area for vias around the hole of a pad or locked via. The converter leaves it out where the copper of the pad covers it, because the router puts no via in a pad. A larger area belongs to the net of the pad. |
| Locked copper that is connected to no pad | Copperline and KiCad count it as a missing connection. The router gets the ends of the track, or the place of the via, as a place to connect. |
| Zone | It gives the router only the connections that `cp_ses_count` counts as missing, and takes the shortest ones. KiCad fills the zone later. |
| Shape other than a circle or rectangle | It uses rectangles that contain the shape. |
| Locked track of the same net that is safe to connect to | It gives locked copper as an obstacle that belongs to the net. As a fixed track, it stopped the router on boards that it can route. |
| Partial result | None. If the router stops early, there is no session. |

The tests in [`adapters/router-trial/test`](../adapters/router-trial/test) cover these conversions.

## Results

**These numbers are from before the last changes of the router job and of this tool. A new run is necessary.**

The run is from 2026-12-23, with commit `4b35fd2f` of this tool, which contains commit `4f43ec48` of the router job ([issue #68](https://github.com/Gopalzz-work/copperline/issues/68)). The limit was 300 s, on 4 processors (Intel Xeon, 2.1 GHz) with Node.js 22.24.0.

| | Freerouting | tscircuit normal | tscircuit wide | tscircuit, better run |
| --- | ---: | ---: | ---: | ---: |
| Complete, of 15 KiCad demo boards | 5 | 4 | 0 | 4 |
| Complete, of 7 generated boards | 7 | 1 | 6 | 6 |
| Boards with a result to check | 22 of 22 | 17 of 22 | 8 of 14 | |
| Failed obligations in these results | 59 | 972 | 8 | |

`wide` runs only on the 14 boards that have classes with different widths. The number 972 is a minimum, because KiCad cut two lists for interf_u, which has 766 of them.

The tscircuit router was faster on 9 of the 10 boards that both completed. On `generated:14:100:4` it was slower.

`Custom rules` is `none` for each board: only the demonstration boards `vme-wren` and `jetson-agx-thor-baseboard` have a `.kicad_dru` file, and they are not in the comparison.

`Missing` has no number when the session check refused the session. `Open nets` are nets of the routers that KiCad does not find connected.

| Board | Pads/layers | Custom rules | Router | Complete | Seconds | Missing | Open nets in KiCad | Failed obligations |
| --- | --- | --- | --- | --- | ---: | --- | ---: | --- |
| ecc83-pp | 33/2 | none | Freerouting | **yes** | 5.8 | 0 of 12 | 0 | 0 |
|  |  | none | tscircuit normal | **yes** | 0.9 | 0 of 12 | 0 | 0 |
| ecc83-pp_v2 | 34/2 | none | Freerouting | **yes** | 2.3 | 0 of 12 | 0 | 0 |
|  |  | none | tscircuit normal | **yes** | 1.7 | 0 of 12 | 0 | 0 |
| sonde xilinx | 108/2 | none | Freerouting | **yes** | 5.9 | 0 of 45 | 0 | 0 |
|  |  | none | tscircuit normal | **yes** | 3.9 | 0 of 45 | 0 | 0 |
| complex_hierarchy | 165/2 | none | Freerouting | no | 21.1 | 5 of 76 | 6 | 2 (starved thermal 2) |
|  |  | none | tscircuit normal | no | 113.3 | - | 1 | 138 (track too narrow 1, solder mask bridge 12, starved thermal 2, clearance 85, shorting items 38) |
|  |  | none | tscircuit wide | no | 34.6 | - | - | no result: router failed |
| pic_programmer | 240/2 | none | Freerouting | no | 24.8 | 3 of 77 | 2 | 0 |
|  |  | none | tscircuit normal | no | 8.0 | - | 1 | 3 (track too narrow 1, clearance 2) |
|  |  | none | tscircuit wide | no | 62.2 | - | 1 | 8 (track too narrow 1, clearance 7) |
| StickHub | 273/2 | none | Freerouting | no | 228.9 | 1 of 93 | 1 | 14 (copper outside 2, solder mask bridge 12) |
|  |  | none | tscircuit normal | no | 113.8 | - | - | no result: router failed |
| interf_u | 379/2 | none | Freerouting | no | 227.2 | 0 of 143 | 1 | 5 (starved thermal 5) |
|  |  | none | tscircuit normal | no | 166.7 | - | 1 | 766 (track too narrow 1, solder mask bridge 48, starved thermal 8, hole to hole 1, clearance 499, shorting items 199, tracks crossing 4, hole clearance 6), list cut |
|  |  | none | tscircuit wide | no | 300.8 | - | - | no result: time limit |
| multichannel_mixer | 327/2 | none | Freerouting | **yes** | 76.8 | 0 of 152 | 0 | 0 |
|  |  | none | tscircuit normal | no | 42.8 | 0 of 152 | 1 | 1 (starved thermal 1) |
| multichannel_mixer-unrouted | 327/2 | none | Freerouting | **yes** | 12.3 | 0 of 102 | 0 | 0 |
|  |  | none | tscircuit normal | **yes** | 5.3 | 0 of 102 | 0 | 0 |
| RoyalBlue54L-Feather | 389/8 | none | Freerouting | no | 229.5 | 30 of 106 | 25 | 0 |
|  |  | none | tscircuit normal | no | 307.6 | - | - | no result: time limit |
| One-Air-Max | 655/4 | none | Freerouting | no | 228.6 | 2 of 242 | 6 | 15 (solder mask bridge 15) |
|  |  | none | tscircuit normal | no | 109.4 | - | 6 | 27 (track too narrow 1, solder mask bridge 26) |
| tinytapeout-demo | 753/4 | none | Freerouting | no | 229.1 | 72 of 270 | 39 | 10 (copper outside 10) |
|  |  | none | tscircuit normal | no | 0.1 | - | - | no result: converter refused the job |
|  |  | none | tscircuit wide | no | 0.1 | - | - | no result: converter refused the job |
| CM5_MINIMA_3 | 617/6 | none | Freerouting | no | 243.5 | 1 of 123 | 3 | 13 (copper outside 13) |
|  |  | none | tscircuit normal | no | 166.4 | - | 1 | 2 (track too narrow 1, clearance 1) |
|  |  | none | tscircuit wide | no | 116.9 | 0 of 123 | 1 | 0 |
| kit-dev-coldfire-xilinx_5213 | 821/4 | none | Freerouting | no | 229.3 | 63 of 441 | 19 | 0 |
|  |  | none | tscircuit normal | no | 300.5 | - | - | no result: time limit |
|  |  | none | tscircuit wide | no | 310.3 | - | - | no result: time limit |
| video | 2118/4 | none | Freerouting | no | 230.3 | 752 of 1279 | 212 | 0, list cut |
|  |  | none | tscircuit normal | no | 300.7 | - | - | no result: time limit |
|  |  | none | tscircuit wide | no | 300.6 | - | - | no result: time limit |
| generated:1:9:2 | 41/2 | none | Freerouting | **yes** | 7.3 | 0 of 20 | 0 | 0 |
|  |  | none | tscircuit normal | **yes** | 1.3 | 0 of 20 | 0 | 0 |
|  |  | none | tscircuit wide | **yes** | 1.3 | 0 of 20 | 0 | 0 |
| generated:2:25:4 | 84/4 | none | Freerouting | **yes** | 10.5 | 0 of 43 | 0 | 0 |
|  |  | none | tscircuit normal | no | 3.2 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | **yes** | 4.9 | 0 of 43 | 0 | 0 |
| generated:11:49:2 | 170/2 | none | Freerouting | **yes** | 28.4 | 0 of 108 | 0 | 0 |
|  |  | none | tscircuit normal | no | 15.4 | - | 0 | 30 (track too narrow 1, clearance 29) |
|  |  | none | tscircuit wide | **yes** | 15.4 | 0 of 108 | 0 | 0 |
| generated:12:49:4 | 175/4 | none | Freerouting | **yes** | 11.2 | 0 of 94 | 0 | 0 |
|  |  | none | tscircuit normal | no | 10.3 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | **yes** | 7.0 | 0 of 94 | 0 | 0 |
| generated:13:100:2 | 332/2 | none | Freerouting | **yes** | 50.4 | 0 of 206 | 0 | 0 |
|  |  | none | tscircuit normal | no | 30.9 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | **yes** | 33.4 | 0 of 206 | 0 | 0 |
| generated:14:100:4 | 346/4 | none | Freerouting | **yes** | 52.8 | 0 of 204 | 0 | 0 |
|  |  | none | tscircuit normal | no | 37.1 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | **yes** | 78.2 | 0 of 204 | 0 | 0 |
| generated:15:196:4 | 686/4 | none | Freerouting | **yes** | 145.4 | 0 of 393 | 0 | 0 |
|  |  | none | tscircuit normal | no | 100.9 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | no | 300.5 | - | - | no result: time limit |

## Is the converter the cause?

These tests looked for a mistake in the comparison that is unfair to the tscircuit router.

- **Locked tracks.** They did find one mistake. The first versions gave locked tracks to the router as fixed tracks of its own format. With locked copper as obstacles, it routed CM5_MINIMA_3 and One-Air-Max, where it had no result before, and it completed two more demo boards. The results above contain this correction.
- **Errors in its own input.** The tool compares the new tracks with the pads and areas that the router got, with the clearance that it got. It does not compare two new tracks. On five demo boards the router reported a solved board that breaks these rules: complex_hierarchy (112 places), pic_programmer (4), interf_u (291), One-Air-Max (4) and CM5_MINIMA_3 (3). The converter is not the cause of these.
- **Easier rules.** With the correction, these changes did not help: vias in pads (StickHub, tinytapeout, RoyalBlue54L-Feather, complex_hierarchy, pic_programmer), the smallest clearance (StickHub), no closed areas (complex_hierarchy) and `effort` 3 (pic_programmer). StickHub still stopped with "No path". These tests are single runs, up to 280 s, some of them beside other work on the same computer.
- **More time.** An earlier version ran with 900 s. The generated board 14 was complete after 255 s. The router said that board 15 was solved after 655 s, but the session check found a short.

The router gives the same result for the same input. The harness also found errors that were put in: a track that crosses other tracks gave shorts, and removed tracks gave unconnected items.

[`ablate.mjs`](../adapters/router-trial/ablate.mjs) repeats the tests with easier rules on a job of an earlier run.

## How sure the result is

The rule needs *more* completed boards from the tscircuit router. It had fewer in each full run, so the decision is safe. The distance of two boards is small, and these points can change it:

- **Freerouting can vary.** It completed sonde xilinx in this run. In the run before, with a slightly older version of the tool, one net stayed open.
- **tinytapeout-demo had no tscircuit result in this run.** The converter counted 268 connections and Copperline 270. Two pieces of locked copper on this board are connected to no pad, and the converter did not give them to the router. This is corrected. The board stays in the comparison: with its own tracks KiCad reports three short circuits on it, and the engine refuses it (`board_short`). But the tool removes the tracks of the nets for the routers from each board before the run, and then KiCad reports no short circuit.
- **Two boards were nearly complete.** On CM5_MINIMA_3 (wide) and multichannel_mixer, only the ground net was open in KiCad after the zones were filled. multichannel_mixer also had one new thermal error. If both counted as complete, the router would have 12 boards, the same as Freerouting and not more.
- **The router job is newer now.** The design file, the session check and the rule for a complete board changed after this run. The run must be repeated with them.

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
