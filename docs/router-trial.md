# Comparison of two routers

Copperline sends ordinary nets to Freerouting 2.6.0. [Issue #69](https://github.com/Gopalzz-work/copperline/issues/69) asks if a second router, [`@tscircuit/capacity-autorouter`](https://www.npmjs.com/package/@tscircuit/capacity-autorouter) 0.0.1190, does better on the same boards.

**Decision: do not adopt the tscircuit router. Keep Freerouting.** The rule was: adopt it only if it completes more boards without more failed obligations. Freerouting completed 12 of 22 boards. The tscircuit router completed 10, with the better of its two runs for each board. It completed no board that Freerouting did not complete.

The engine does not contain, start or need the second router. [`adapters/router-trial`](../adapters/router-trial) is a tool for developers. It needs Node.js and no Python.

## What is the same for both routers

- **Board and rules.** Copperline writes one design file and one settings file for each board, with the code in [Routing with Freerouting](freerouting.md). Freerouting reads the design file. The tool converts the same file to the input of the tscircuit router.
- **Locked objects.** Before a run, the tool removes the tracks and vias of the nets that it gives to the routers. Some nets are not for the routers and keep all their tracks: each net of a differential pair (from its name), and each eighth other net with 2 to 6 pads. A track that is locked in the file also stays. No router can move this copper.
- **Time limit.** Each router has the same limit for a board, for its complete process. A result after the limit does not count. The times are not fully equal: Freerouting stops itself after three quarters of the limit (225 s of 300 s), so that it has time to save its result. The tscircuit router gets the complete time, up to 75 s more. This is an advantage for the tscircuit router. See [Is the comparison fair?](#is-the-comparison-fair)
- **Finished router.** A session is used only when the router has the exact version, a good exit code and a written result. Freerouting gets the arguments of the engine, also those that send its network requests to a closed port.
- **Session check.** `cp_ses_check` reads both sessions. It refuses, for example, a short, a narrow track, a track in a closed area and a changed locked track. It knows only two distances: the holes of new vias (`near_vias`) and copper that KiCad brings back (`near_rings`). KiCad checks all others.
- **Boards that no router gets.** Before the route, the tool asks the same questions as the engine. A board with a short circuit (`board_short`), without a missing connection or with too much work is refused for both routers. No board of this comparison is refused.
- **Custom rules.** Copperline and the routers do not use the custom rules of a project (`.kicad_dru`). The tool reads the file and shows `custom_rules` for both routers: `none`, or `not_used` when the project has some. An unknown value is never a complete board. KiCad gets the file with each board and checks the rules.
- **KiCad check.** KiCad 10.0.9 always fills the zones again, and checks both boards with the rules of the project. For a needed check without a value in the project, the tool sets it to an error. KiCad only warns about `hole_to_hole` by default, and the tool does not read warnings. Each error counts that the board did not have before routing. The type and the objects of an error are compared, not the number of errors.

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
| One via for several connections of a net | The router lists the via once for each connection. The converter writes it once. |
| Small shape in the copper of a pad | It leaves the small shape out, because the router makes its tracks as narrow as the smallest shape at their end. |
| Partial result | None. If the router stops early, there is no session. |

The tests in [`adapters/router-trial/test`](../adapters/router-trial/test) cover these conversions.

## Results

| Completed boards, of 22 | Freerouting | tscircuit normal | tscircuit wide | tscircuit, better run |
| --- | ---: | ---: | ---: | ---: |
| As measured, with two faults in the converter | 12 | 5 | 3 | 7 |
| **Corrected: the result of this comparison** | **12** | **5** | **6** | **10** |
| Corrected, but without the rule for the track width | 12 | 10 | 6 | 11 |

- **As measured.** One run of all boards on 2026-12-30 with commit `5528f422`. The limit was 300 s, on 4 processors of an Intel Core i9-10850K with Node.js 22.24.0. Other work on the computer was small: the median load was 1.5 and the largest 4.8.
- **Corrected.** The same day with commit `61c6f7c9`. The tool checked the saved sessions again with `--saved`. It used a saved session only when the router would get the same input. This was false for the tscircuit router on two boards, so it routed pic_programmer (two runs) and One-Air-Max again. Freerouting did not run again. Other work used the computer during these routes: the load was 14 to 26. So their times are too long, and the router had 3 processors. No time limit decided a result: One-Air-Max stopped at the limit in a first try, with a load of 20 to 25, and the second try had a result after 256.6 s. In the measured run it needed 137.0 s.
- **Without the rule for the track width.** The third line is not a permitted result. It shows how much one rule changes. See [Is the comparison fair?](#is-the-comparison-fair)

The corrected result in detail:

| | Freerouting | tscircuit normal | tscircuit wide | tscircuit, better run |
| --- | ---: | ---: | ---: | ---: |
| Complete, of 15 KiCad demo boards | 5 | 4 | 0 | 4 |
| Complete, of 7 generated boards | 7 | 1 | 6 | 6 |
| Boards with a result to check | 22 of 22 | 17 of 22 | 8 of 14 | |
| Failed obligations in these results | 41 | 1,899 | 9 | |

`wide` runs only on the 14 boards that have classes with different widths. The number 1,899 is a minimum, because KiCad cut two lists each for interf_u (766) and One-Air-Max (951).

The tscircuit router was faster on 6 of the 10 boards that both completed. Freerouting was faster on ecc83-pp, ecc83-pp_v2, sonde xilinx (by 0.02 s) and `generated:14:100:4`.

`Custom rules` is `none` for each board: only the demonstration boards `vme-wren` and `jetson-agx-thor-baseboard` have a `.kicad_dru` file, and they are not in the comparison.

`Session` is `saved` for a new check of a saved session, and `new` for a new route. The seconds of a saved session are from its route. `Missing` has no number when the session check refused the session. `Open nets` are nets of the routers that KiCad does not find connected.

| Board | Pads/layers | Custom rules | Router | Session | Complete | Seconds | Missing | Open nets in KiCad | Failed obligations |
| --- | --- | --- | --- | --- | --- | ---: | --- | ---: | --- |
| ecc83-pp | 33/2 | none | Freerouting | saved | **yes** | 0.8 | 0 of 12 | 0 | 0 |
|  |  | none | tscircuit normal | saved | **yes** | 1.4 | 0 of 12 | 0 | 0 |
| ecc83-pp_v2 | 34/2 | none | Freerouting | saved | **yes** | 0.6 | 0 of 12 | 0 | 0 |
|  |  | none | tscircuit normal | saved | **yes** | 2.0 | 0 of 12 | 0 | 0 |
| sonde xilinx | 108/2 | none | Freerouting | saved | **yes** | 3.6 | 0 of 45 | 0 | 0 |
|  |  | none | tscircuit normal | saved | **yes** | 3.7 | 0 of 45 | 0 | 0 |
| complex_hierarchy | 165/2 | none | Freerouting | saved | no | 27.9 | 5 of 76 | 6 | 3 (starved thermal 3) |
|  |  | none | tscircuit normal | saved | no | 115.3 | - | 1 | 138 (track too narrow 1, solder mask bridge 12, starved thermal 2, clearance 85, shorting items 38) |
|  |  | none | tscircuit wide | saved | no | 41.3 | - | - | no result: router failed |
| pic_programmer | 240/2 | none | Freerouting | saved | no | 24.0 | 3 of 77 | 2 | 0 |
|  |  | none | tscircuit normal | new | no | 16.8 | - | 1 | 6 (track in a closed area 1, clearance 5) |
|  |  | none | tscircuit wide | new | no | 125.9 | - | 1 | 9 (track in a closed area 1, clearance 8) |
| StickHub | 273/2 | none | Freerouting | saved | no | 231.7 | 0 of 93 | 1 | 6 (copper outside 1, solder mask bridge 5) |
|  |  | none | tscircuit normal | saved | no | 142.7 | - | - | no result: router failed |
| interf_u | 379/2 | none | Freerouting | saved | no | 230.5 | 0 of 143 | 1 | 5 (starved thermal 5) |
|  |  | none | tscircuit normal | saved | no | 180.0 | - | 1 | 766 (track too narrow 1, solder mask bridge 48, starved thermal 8, hole to hole 1, clearance 499, shorting items 199, hole clearance 6, tracks crossing 4), list cut |
|  |  | none | tscircuit wide | saved | no | 300.1 | - | - | no result: time limit |
| multichannel_mixer | 327/2 | none | Freerouting | saved | **yes** | 82.9 | 0 of 152 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 40.7 | 0 of 152 | 1 | 1 (starved thermal 1) |
| multichannel_mixer-unrouted | 327/2 | none | Freerouting | saved | **yes** | 10.3 | 0 of 102 | 0 | 0 |
|  |  | none | tscircuit normal | saved | **yes** | 5.3 | 0 of 102 | 0 | 0 |
| RoyalBlue54L-Feather | 389/8 | none | Freerouting | saved | no | 233.3 | 33 of 106 | 27 | 0 |
|  |  | none | tscircuit normal | saved | no | 330.2 | - | - | no result: time limit |
| One-Air-Max | 655/4 | none | Freerouting | saved | no | 232.5 | 4 of 232 | 8 | 4 (solder mask bridge 4) |
|  |  | none | tscircuit normal | new | no | 256.6 | - | 9 | 951 (track too narrow 1, solder mask bridge 189, clearance 426, shorting items 199, hole clearance 133, tracks crossing 3), list cut |
| tinytapeout-demo | 753/4 | none | Freerouting | saved | no | 233.2 | 72 of 270 | 39 | 10 (copper outside 10) |
|  |  | none | tscircuit normal | saved | no | 300.2 | - | - | no result: time limit |
|  |  | none | tscircuit wide | saved | no | 300.2 | - | - | no result: time limit |
| CM5_MINIMA_3 | 617/6 | none | Freerouting | saved | no | 247.8 | 2 of 123 | 4 | 13 (copper outside 13) |
|  |  | none | tscircuit normal | saved | no | 125.9 | - | 1 | 2 (track too narrow 1, clearance 1) |
|  |  | none | tscircuit wide | saved | no | 248.3 | 0 of 123 | 1 | 0 |
| kit-dev-coldfire-xilinx_5213 | 821/4 | none | Freerouting | saved | no | 233.5 | 61 of 441 | 9 | 0 |
|  |  | none | tscircuit normal | saved | no | 304.0 | - | - | no result: time limit |
|  |  | none | tscircuit wide | saved | no | 317.0 | - | - | no result: time limit |
| video | 2118/4 | none | Freerouting | saved | no | 235.0 | 789 of 1279 | 219 | 0, list cut |
|  |  | none | tscircuit normal | saved | no | 300.2 | - | - | no result: time limit |
|  |  | none | tscircuit wide | saved | no | 300.2 | - | - | no result: time limit |
| generated:1:9:2 | 41/2 | none | Freerouting | saved | **yes** | 3.3 | 0 of 20 | 0 | 0 |
|  |  | none | tscircuit normal | saved | **yes** | 1.4 | 0 of 20 | 0 | 0 |
|  |  | none | tscircuit wide | saved | **yes** | 1.4 | 0 of 20 | 0 | 0 |
| generated:2:25:4 | 84/4 | none | Freerouting | saved | **yes** | 7.8 | 0 of 43 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 3.4 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | saved | **yes** | 4.8 | 0 of 43 | 0 | 0 |
| generated:11:49:2 | 170/2 | none | Freerouting | saved | **yes** | 27.3 | 0 of 108 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 15.5 | - | 0 | 30 (track too narrow 1, clearance 29) |
|  |  | none | tscircuit wide | saved | **yes** | 14.6 | 0 of 108 | 0 | 0 |
| generated:12:49:4 | 175/4 | none | Freerouting | saved | **yes** | 9.0 | 0 of 94 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 9.6 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | saved | **yes** | 6.3 | 0 of 94 | 0 | 0 |
| generated:13:100:2 | 332/2 | none | Freerouting | saved | **yes** | 41.8 | 0 of 206 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 30.3 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | saved | **yes** | 34.6 | 0 of 206 | 0 | 0 |
| generated:14:100:4 | 346/4 | none | Freerouting | saved | **yes** | 71.7 | 0 of 204 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 43.3 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | saved | **yes** | 75.2 | 0 of 204 | 0 | 0 |
| generated:15:196:4 | 686/4 | none | Freerouting | saved | **yes** | 145.7 | 0 of 393 | 0 | 0 |
|  |  | none | tscircuit normal | saved | no | 100.8 | - | 0 | 1 (track too narrow 1) |
|  |  | none | tscircuit wide | saved | no | 300.1 | - | - | no result: time limit |

## Is the comparison fair?

These points were examined because each can change the result for one router.

- **Time.** The tscircuit router has up to 75 s more. This did not change a result. More time can only help Freerouting, and it completed none of the 8 boards where its own limit stopped it. Each complete board of the tscircuit router needed 75.2 s or less.
- **Track width.** The session check wants the width of the net class, for both routers. KiCad wants only the minimum of the board, so this rule is stricter than KiCad. The router takes the width of a net as a wish: on the generated boards it made tracks of 0.2 mm for nets with 0.4 mm. This is the only fault in the normal run on generated boards 2, 12, 13, 14 and 15. A person gave these widths for a reason, so the rule stays. Without it, the tscircuit router completes 11 boards. This is still not more than Freerouting.
- **Shared vias (fault of the converter, corrected).** The router lists a via once for each connection that uses it. The converter wrote it each time, and the session check found two holes at the same place (`near_vias`). So generated boards 11, 13 and 14 were not complete in the measured run. Older versions of the session check did not count this.
- **Small shapes in a pad (fault of the converter, corrected).** One pad of One-Air-Max has a disc of 10 µm in its copper, and a pad of pic_programmer has a small square. The router made its tracks as narrow as these shapes. With the correction, the router tried other tracks, but both boards still have errors: a track in a closed area on pic_programmer, and a narrow track and more than 199 shorts on One-Air-Max.
- **Locked tracks (corrected before).** The first versions gave locked tracks to the router as fixed tracks of its own format. As obstacles of the net, they let the router finish boards where it had no result.
- **Errors in its own input.** The tool compares the new tracks with the pads and areas that the router got, with the clearance that it got. It does not compare two new tracks. On five demo boards (complex_hierarchy, pic_programmer, interf_u, One-Air-Max and CM5_MINIMA_3) the router reported a solved board that breaks these rules. The converter is not the cause of these.
- **Easier rules.** In tests with an earlier version, these changes did not help: vias in pads (StickHub, tinytapeout, RoyalBlue54L-Feather, complex_hierarchy, pic_programmer), the smallest clearance (StickHub), no closed areas (complex_hierarchy) and `effort` 3 (pic_programmer). These tests are single runs, up to 280 s, some of them beside other work on the same computer.
- **More time for the tscircuit router.** An earlier version ran with 900 s. Generated board 14 was complete after 255 s. The router said that board 15 was solved after 655 s, but the session check found a short.

The tests also found errors that were put in: a track that crosses other tracks gave shorts, and removed tracks gave unconnected items. [`ablate.mjs`](../adapters/router-trial/ablate.mjs) repeats the tests with easier rules on a job of an earlier run.

## How sure the result is

The rule needs *more* completed boards from the tscircuit router. It had fewer in each line of the first table, and it completed no board that Freerouting did not complete. So the decision is safe. The distance of two boards is small, and these points can change it:

- **Freerouting can vary.** It completed sonde xilinx in the last two complete runs. In an earlier run, one net stayed open.
- **Two boards were nearly complete.** On CM5_MINIMA_3 (wide) and multichannel_mixer, only the ground net was open in KiCad after the zones were filled. multichannel_mixer also had one new thermal error. Freerouting completed multichannel_mixer. If both counted as complete, the tscircuit router would have 12 boards. But then interf_u must count for Freerouting too, with the same kind of errors, and Freerouting would have 13. Only with two weaker rules for the tscircuit router alone, this one and no rule for the track width, would it have more boards than Freerouting.
- **tinytapeout-demo stays in the comparison.** With its own tracks KiCad reports three short circuits on it, and the engine refuses it (`board_short`). But the tool removes the tracks of the nets for the routers from each board before the run, and then KiCad reports no short circuit. No router completed it.
- **KiCad varies by one error.** Two checks of the same StickHub or One-Air-Max session gave one solder mask error more or less. No complete board changed.

## Limits of this comparison

- The boards are examples. They are not a sample of the boards of users. The KiCad demo boards were routed by people, with vias and tracks that no autorouter would choose.
- One result for each router and board. Freerouting can give a slightly different result each time.
- Freerouting used 2 to 3 of the 4 processors. The tscircuit router uses one. The times are elapsed times, not processor times.
- jetson-agx-thor and vme-wren were left out because of their size. The microwave and RoyalBlue54L-NFC-Antenna demo boards have nothing to route.
- The routers did not get pairs, matched lengths or power copper. Copperline does not send those to a router.
- The comparison ran only on Linux (WSL 2, Ubuntu 24.04).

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

With `--saved <directory of an earlier run>`, a router does not run again when its input is equal. The tool checks its saved session with the current engine and KiCad. `source` in the report is then `saved`, not `route`. A new route has the load of the computer before and after it.

The KiCad boards are the `demos` directory of [KiCad](https://gitlab.com/kicad/code/kicad) at commit `e432beac2668303194ba2040274f9e5efe773fc0`. This repository does not contain them.

Run the tscircuit router only on boards that you trust with its packages: it has 61 packages in its lock file, they run without isolation, and `npm audit` reports known faults in some of them.

`.github/checks/router-trial.sh` runs the Node.js tests without a router. The case `installed_router_trial` checks one saved session, and that changed sessions are refused.
