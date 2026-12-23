# Local router

Copperline has its own router for short connections that need care, such as decoupling, hot loops and thermal vias. Ordinary nets go to [Freerouting](freerouting.md). The router connects the copper of one net with new tracks and vias. It works in C and needs no other program.

No command uses it yet. This is its first part: the search for a way, the clearances, and the explanation when there is no way. The part that reads a KiCad board and writes the tracks to it follows in [issue #66](https://github.com/Gopalzz-work/copperline/issues/66).

| Question | Section |
| --- | --- |
| How do I call it? | [Use it in C](#use-it-in-c) |
| Which copper can it make? | [New copper](#new-copper) |
| What does it say when a net cannot be routed? | [A net without a way](#a-net-without-a-way) |
| How does it find a way? | [How it works](#how-it-works) |
| How fast is it? | [Speed](#speed) |
| What can it not do? | [Limits](#limits) |

## Use it in C

The comments in `engine/src/route.h` are the reference for each value.

```c
CpRouteResult result = {.tracks = tracks, .track_capacity = 4096U, .vias = vias, .via_capacity = 512U};
const CpRouteOutcome outcome = cp_route_connect(&scene, &rule, &memory, &result);
```

| Input | Content |
| --- | --- |
| Scene | The copper, holes, board edges and forbidden areas near the net, with a clearance for each. The pads, vias, tracks and areas of the net where a new track can start or end. The box that the router never leaves. |
| Rule | The preferred and the smallest track width, the clearances, the size of new vias, and the layers for new tracks. |
| Memory | 64 MiB is good for four layers, and 8 MiB is the minimum. The router allocates nothing. With less memory, more nets end with `CP_ROUTE_WORK_LIMIT`. |

The caller says which pads and tracks are already connected: they have the same group number. The router connects all groups.

The result is `CP_ROUTE_COMPLETE`, `CP_ROUTE_PARTIAL` or `CP_ROUTE_REFUSED`. The router checks all sizes and values before it uses its memory. It refuses a wrong value or a scene above a limit, and names it in `detail`.

The router changes nothing in the scene. The caller decides what to do with the new tracks and vias. When a later step fails, the caller still has the result.

## New copper

- A track is horizontal, vertical or at exactly 45 degrees. Two tracks of one connection meet at 135 degrees or more.
- A track goes exactly to the middle of a pad or via. At a track of the net, it can end at each place on it.
- A track has the preferred width. Where there is no space for it, it has the smallest width of the rule. It never has less.
- A new via goes through all layers. The rule for holes counts for each net, also for two vias of the same connection.
- The clearance to an item is measured from its real shape, also when that shape is a polygon. An item has a larger clearance when its own value is larger than that of the rule.
- The router moves and removes nothing.

The same input gives the same tracks, vias and explanation. There is no random number, so there is no seed.

`cp_route_check` measures tracks and vias against a scene and gives the first violation, with the measured and the necessary distance. It uses the [exact distances](copper-geometry.md) and nothing from the search. A track below the preferred width but not below the smallest width is no violation. The router measures each of its own routes with this function. A route that fails is never in the result.

## A net without a way

A partial result has the connections that are complete, and for the shortest missing one:

| Field | Content |
| --- | --- |
| `partial_track`, `partial_via` | Where the best part of this connection starts in the arrays. It goes from one end to the place that is nearest to the other. The search tries both ends and keeps the better part. |
| `open_from`, `open_to` | The two ends that have no connection |
| `blockers` | The objects in the way. Without them, this connection has a way. It is one possible set, with as little copper to cross as the search can find. |
| `reason` | See the next table |
| `step` | The grid of the search that gave the reason |

| Reason | Meaning |
| --- | --- |
| `CP_ROUTE_END_CLOSED` | No track of the smallest width can leave the pad, via or track, also on the finest grid. |
| `CP_ROUTE_NO_WAY` | Other objects close each way, also on the finest grid. |
| `CP_ROUTE_NO_LAYER` | The rule closes the way: the two ends have no layer in common, and the rule has no via or no track on their layer. There is no object in the way. |
| `CP_ROUTE_REGION` | The way can be outside of the largest region of the search. |
| `CP_ROUTE_WORK_LIMIT` | A way can exist, but the router cannot find it. The memory is too small for the finest grid, the arrays for the result are full, or each way that the search found has two vias too near to each other. |
| `CP_ROUTE_CHECK_FAILED` | The measurement refused a route. This is a defect of the router. |

The router never makes a width or a clearance smaller to finish a net.

## How it works

1. It takes the two groups that are nearest to each other, and a region around them.
2. It puts a grid on each layer and marks the points and lines that are too near to an item. The marks come from the exact distance to the real shape, for the preferred width, the smallest width and a via.
3. It searches for the cheapest way with the A* method. Length, corners, vias and narrow tracks have a cost. Short lines at 45 degrees connect a pad that is between the points of the grid.
4. It makes the way shorter and removes corners. Then `cp_route_check` measures the new tracks and vias.
5. If there is no way, it searches from the other end, on a finer grid, and in a larger region. The steps of the grid are 0.1, 0.05 and 0.025 mm.
6. When a coarser grid has no way out of a place, a simple and faster search looks at this place on the finest grid. It visits each point that new copper can reach. Only when this grid is closed too, the router says that there is no way.
7. The new copper joins the two groups, and the router takes the next pair.

## Speed

Measured on one core of an Intel Xeon cloud processor with GCC 13.3.0, on a synthetic board of 100 × 100 mm with 500 parts, 2,000 pads, 500 nets of four pads and two layers. Each net has the copper of all nets before it as an obstacle. The limit in the [specification](specs/2026-12-22-phase-2-pcb.md) is 100 ms for 95 of 100 local nets.

| Pin distance | Median | 95 of 100 below | Longest | Nets without a complete route |
| --- | --- | --- | --- | --- |
| 0.8 mm | 4 ms | 12 ms | 118 ms | 2 |
| 0.5 mm | 5 ms | 24 ms | 262 ms | 61 |

The nets without a complete route are those that earlier nets have closed. The router does not move earlier nets yet. The table is from the version before the last corrections. `unit_route_speed` measures the first 100 nets at 0.8 mm, and ten nets with a closed pad, in each test run.

## Limits

- It does not move or remove existing tracks yet, also not its own.
- It routes one net at a time, and does not know pairs, lengths or impedance. [Issue #67](https://github.com/Gopalzz-work/copperline/issues/67) has these.
- An opening that is too small for the finest grid of 0.025 mm can stay unused. It is then reported as closed. The router finds an opening that has a line of this grid, or says that its memory or its region is too small.
- The largest region of the search goes beyond the two ends by eight times their distance, and by at least 32 mm.
- At a pad, a via or an existing track, the angle to a new track can be less than 135 degrees.
- It connects only the ends that the caller gives. A thermal via or a wide area of copper needs a caller that asks for it.
- A net needs more time when it has many large items around it. There is no limit of the time: 5,000 large items needed 14 to 19 s.
- A group with areas of more than 65,536 places of the grid can end with `CP_ROUTE_WORK_LIMIT`, although it has a way.
- The region of a search is around the two nearest ends of two groups. When they have a way only from ends that are far away, the reason is `CP_ROUTE_REGION`.
- It can put a via in the middle of a pad. No option prevents that yet. An area without vias on the pad does.
- At most 131,072 items, 2,048 ends and 64 groups in one scene, and widths and clearances of at most 20 mm.

## Evidence

| Check | Result |
| --- | --- |
| Random boards with pads, tracks, polygons, holes, areas and mazes of narrow openings | The test measures each result with its own calculation of clearance, width, angle and connection. 1,300 boards have no difference. |
| Nets without a way | On the same boards, a separate search on a grid of points found no way for each missing connection. Its points are 0.05 mm apart, so it does not see each narrow opening. Without the named objects, the router connected each of these nets. |
| Narrow openings | Boards with one opening of a known size, which only the finest grid has. The router finds each one that fits into its memory, and never says that there is no way. |
| Violations | `unit_route_check` has the exact limit for each kind of item: at the limit, copper is permitted, and 1 nm nearer, it is refused. |
| The same tracks everywhere | 40 random boards have a fixed check number in `unit_route_same`. GCC and Clang on x64, GCC on emulated ARM64 and a MinGW program under Wine give it. |
| Deliberate faults | About 170 faults were put into the code, one at a time. A test failed for most of them. About 30 made no test fail. By reading the code, they change only the speed or the length of a track, or they cannot happen. |

No route of this part was opened in KiCad yet. This follows with the part that reads and writes boards.
