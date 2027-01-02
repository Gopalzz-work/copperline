# Local router

Copperline has its own router for short connections that need care, such as decoupling, hot loops and thermal vias. Ordinary nets go to [Freerouting](freerouting.md). The router connects the copper of one net with new tracks and vias. It works in C and needs no other program.

No command uses it yet. It has two layers. The lower one (`route.h`) finds a way in a scene of shapes. The upper one (`route_board.h`) makes that scene from a KiCad board, checks the new copper together with the board, and makes the edits. A third part (`route_move.h`) routes more than one net in one call and can move the tracks that the router made before.

| Question | Section |
| --- | --- |
| How do I route a net on a KiCad board? | [On a KiCad board](#on-a-kicad-board) |
| When is a net complete? | [The answer for a net](#the-answer-for-a-net) |
| How do I route in a scene of shapes? | [Use it in C](#use-it-in-c) |
| Which copper can it make? | [New copper](#new-copper) |
| What does it say when a net cannot be routed? | [A net without a way](#a-net-without-a-way) |
| How does it find a way? | [How it works](#how-it-works) |
| Which tracks does it move, and how does it know them? | [Own tracks](#own-tracks) |
| How fast is it? | [Speed](#speed) |
| What can it not do? | [Limits](#limits) |

## On a KiCad board

The comments in `engine/src/route_board.h` are the reference for each value.

1. Make the job of the board with `cp_dsn_board_job` and `keep_tracks`. It is the job that [Freerouting](freerouting.md#the-job-from-a-kicad-board) gets, so both routers have the same rules, areas and refused nets.
2. `cp_route_board_open` looks for a short circuit and reads the copper, holes, areas, edges, zones and mask openings.
3. `cp_route_board_run` routes one net. Call it for each net. The new copper of a net is an obstacle for the next one.
4. `cp_route_board_check` examines all new copper together with the board.
5. `cp_route_board_answer` gives the state of a net.
6. `cp_route_board_edits` gives the edits. It refuses them (`not_checked`) when the last change has no successful check.
7. Fill the zones, and run the design rules check of KiCad. Only then report a success to a person.

A failed step removes nothing: the copper of the nets before it stays, and you can do the step again. `cp_route_board_remove` removes the new copper of one net.

| Request | Meaning |
| --- | --- |
| `pads` | The pads to connect. Without it, the router connects all pads, tracks and vias of the net. As for KiCad, a separate track is a part that needs a connection. |
| `width`, `min_width` | The preferred and the smallest width. Without them, both are the width of the net class. A smaller width is only used when it is in the request, and it is never below the minimum of the board. |
| `layers`, `no_vias` | The layers for new tracks, and no new vias. The router refuses a layer that is not for tracks, such as a power layer. |
| `via_in_pad` | Permits a new via in a pad without a hole. It is off by default, because solder flows into the hole. `via_to_pad` is an additional distance to such a pad. |
| `through_zones` | The filled copper of other nets is no obstacle. KiCad then fills these zones again around the new tracks, and a zone can become two parts. A teardrop is always an obstacle. |

These boards and nets are refused before the search:

| Reason | Cause |
| --- | --- |
| `board_short` | The board already has a short circuit. The maintainer decided this for both routers. |
| `invalid_route_net` | The net does not exist, has no pad, or has copper that no router can connect. [Nets that stay with KiCad](freerouting.md#nets-that-stay-with-kicad) has the causes. |
| `invalid_route_pad`, `invalid_route_width`, `invalid_route_layers`, `invalid_route_options` | A wrong value in the request |
| `limit_exceeded` | A size above a limit, or not sufficient memory. No copper is left out silently. |

### The answer for a net

`CP_ROUTE_COMPLETE` of the search is no answer. The search and the check have no data in common: the check is the one for the sessions of Freerouting ([What the check refuses](freerouting.md#what-the-check-refuses)), and it measures the connections again. It does not measure all clearances. Only the router does that (`cp_route_check`), so the DRC of KiCad is still necessary.

| State | Meaning |
| --- | --- |
| `CP_ROUTE_NET_COMPLETE` | All copper of the net is connected, without a zone. |
| `CP_ROUTE_NET_JOINED` | The pads of the request are connected, without a zone. Other copper of the net is not. |
| `CP_ROUTE_NET_OPEN` | A connection is missing. `missing` has the number. |
| `CP_ROUTE_NOT_CHECKED` | Nobody knows. This is the value of a structure of zeros. `doubt` has the reason. |

| Doubt | Reason |
| --- | --- |
| `CP_ROUTE_DOUBT_NO_CHECK` | There was no check after the last change, or the check refused the new copper. |
| `CP_ROUTE_DOUBT_NET` | No router can connect the net. Its number of missing connections is not known, and it is not 0. |
| `CP_ROUTE_DOUBT_CONTACT` | Before the route, copper of the net is less than 20 µm from copper or a hole of another net, or it overlaps it. The check does not refuse such a small overlap, and KiCad does not always report it before the net is connected. |
| `CP_ROUTE_DOUBT_HOLES` | The hole of a new via is too near to that of another via. |
| `CP_ROUTE_DOUBT_RINGS` | KiCad possibly brings back unused copper that is too near to other copper. |
| `CP_ROUTE_DOUBT_RULES` | The project has custom rules (`.kicad_dru`), or the caller did not look for them. Copperline cannot apply them. |
| `CP_ROUTE_DOUBT_ZONES` | Only a zone makes a connection. A new track can cut a zone, so the filled copper in the file is no proof. After a [plan with own tracks](#how-a-net-moves), also: a zone of the net can lose copper. |

A doubt about holes, rings or rules is for the complete board. Then no net is complete.

### Unused copper that comes back

KiCad can remove the copper of a pad on a layer where nothing connects to it, and other copper can be in this place. When a new track touches the pad there, the copper comes back and can cause a short circuit ([Copper that comes back](freerouting.md#copper-that-comes-back)). The router has two protections:

- Before the search, it looks at each such pad of the net. On a layer where the copper has no space, new tracks keep away from the complete pad. If one layer has no space, new vias keep away too.
- The check then examines this copper again with its own rule. A result in doubt is never complete.

### The distance to each object

The job of Freerouting has no holes, so its clearances are larger where the copper around a hole is narrow. The local router knows holes. So it reads the net classes and the clearances of pads from the board, and it uses these rules. We measured each of them with KiCad 10.0.9. With straight objects, 3 µm nearer is an error, and 3 µm farther is none. For curves and similar shapes, the router keeps [a margin](#shapes-that-are-not-exact). `unit_route_pairs` has a board for each cell where only this rule decides. It also has rotated and custom pads, curves, teardrops, net ties and drawings in footprints.

| Object | New track, or the copper of a new via | The hole of a new via |
| --- | --- | --- |
| Pad, also a rotated or custom pad, or an NPTH with copper | The largest value of both net classes and of the pad or its footprint. A pad without a net has the class `Default` | `min_hole_clearance` |
| Hole of a pad with plating | `min_hole_clearance`, or the clearance of the pad if that is larger | `min_hole_to_hole`, also in the same net. Nothing for a slot |
| The same on a layer without copper of the pad or via, or where KiCad can remove it | Also the net classes | As above |
| NPTH | `min_hole_clearance`, or the clearance of the pad if that is larger. No net class. For a slot also the edge clearance | `min_hole_to_hole`. Nothing for a slot |
| Track, arc, or copper of a via | The larger value of both net classes | `min_hole_clearance` |
| Hole of a via | `min_hole_clearance` on the layers of the via. A blind, buried or micro via has no hole on the other layers | `min_hole_to_hole`, for each kind of via |
| Drawing | The larger value of both net classes. A drawing without a net has the class `Default`, or that of the copper that it touches | `min_hole_clearance` |
| Text on copper | The class `Default`, from a box around the text | `min_hole_clearance` from this box |
| Filled zone or teardrop of another net | The largest value of both net classes and of the zone. Nothing with `through_zones` | `min_hole_clearance` |
| Board edge, and each shape on the layer `Margin` | `min_copper_edge_clearance` | Nothing: the copper is around the hole |
| Area without tracks, or without vias | No contact. KiCad has no clearance for it, but the router keeps that of the net class | Nothing |

KiCad does not look at texts, zones, pads and dimensions on `Margin`. Each clearance and each distance of holes is at least 0.1 µm in the router, also when the project has 0, because KiCad reports copper that touches a hole.

The router is stricter than KiCad in these cases, so a missing way there can be wrong:

- A drawing or curve in a footprint, and a net tie: KiCad uses only the net class of the new copper. A text also has a smaller clearance in KiCad.
- A clearance of a pad that is smaller than the net class has no effect in the router.
- A drawing that touches a net with a smaller clearance than `Default` keeps the clearance of `Default`.
- Two nets of a differential pair with a gap that is smaller than their clearance. The router uses the clearance.
- The unused copper of a pad or via of another net. The router keeps away from it when it is not certain that KiCad removes it.
- An area without tracks: KiCad has no clearance for it.
- A net tie: a net with one is never complete, because the router does not connect it.
- A new via beside the hole of a pad: the area for that hole is as large as the smallest via of the board needs. A wider via then has more distance than necessary.
- A board edge with a curve or a round corner: all edges have the margin of the curve.
- The opening of an arc of more than half a circle, when it is smaller than the clearance and half of the width of a new via or of a round pad. For a track, KiCad then uses the complete circle, but for a via or round pad it uses the real arc. The router closes the opening for all of them. It also closes a place on the inner side of the opening that is as deep as the missing part of the circle.

### Copper that gets a net

KiCad gives a drawing, and a floating track, the net of the pad, track or via that they touch. They then need the clearance of that net class. This also applies to a drawing that has a different net in the file. So the router looks for groups of copper that touch, and each piece of a group has the largest clearance of its nets. Pieces less than 20 µm apart count as touching.

On a layer where KiCad can remove the copper of a pad or via, only the hole gives the net. We measured this with KiCad 10.0.9, for vias and pads, on the front, inside and on the back, and with `keep_end_layers` on and off:

| The drawing touches | Net from KiCad |
| --- | --- |
| The hole of a via, or of a pad with plating, on a layer without copper | Yes |
| Only the unused copper around this hole | No |
| The copper of an outer layer that `keep_end_layers` keeps | Yes |
| The hole of a back drill, on its layers | Yes |
| The hole of an NPTH | No |

A drawing in a footprint never gets a net in KiCad. The router gives it the larger clearance too.

### Shapes that are not exact

KiCad and Copperline do not calculate each shape in the same way. The router adds a margin where the copper of KiCad can be nearer than the copper that it calculates. The methods are from the source of KiCad 10.0.9. We measured the differences: with the margin, no shape of KiCad is more than 0.006 µm nearer than the rule. KiCad itself accepts 0.5 µm.

`max_error` is the largest error of a line that KiCad draws for a curve. It is 5 µm in a new project. The router reads it from the project (0.0001 to 1 mm). It uses this value, but never less than 5 µm. The setup of a board file can also have a `max_error`, but only in a file that a person or another program changed: KiCad 10 removes it when it saves the board, and Copperline refuses files with a format before 20260206. The router then uses the larger value. With this field, KiCad 10.0.9 ignored the rules of the project in a test of a reviewer and used its default values. The router still uses the rules of the project there.

| Shape | KiCad | Copperline | Largest difference before the margin | Margin |
| --- | --- | --- | --- | --- |
| Curve (Bezier) on copper, in a pad, on `Edge.Cuts` or `Margin` | Lines with an error of `max_error`, on both sides of the curve | Lines with an error of 0.5 µm | 4.4 µm, and 98 µm with `max_error` 0.1 mm | `max_error` + 0.5 µm |
| Round corner of a rectangle | Arcs, and for the filled area lines with an error of `max_error` | Lines with an error of 0.5 µm | 0.95 µm, and 14 µm with `max_error` 0.1 mm | `max_error` + 0.5 µm |
| Arc in the outline of a polygon | Lines with an error of 1 µm | Lines with an error of 0.5 µm | 1.0 µm | 1.5 µm |
| Arc in the outline of a rule area | As above | As above | 0.8 µm | The distance is at least 1.5 µm |
| Arc and circle of a drawing, track, pad or edge | Exact | Lines with an error of 0.5 µm | 0.5 µm | 0.5 µm |
| Arc of more than half a circle, with its two ends near each other | The complete circle, when its opening is smaller than the clearance and half of the track width | A line across the opening for such tracks and vias | The complete opening | 1 µm |
| Arc with equal ends | The complete circle | The complete circle | None. Before the correction, the complete circle was missing | None |
| Round pad, oval pad, pad with round corners, trapezoid | Exact | Exact | None | None |
| Pad with chamfers and round corners | A polygon inside the exact shape | The exact shape | None nearer. KiCad can be `max_error` farther | None. With a `max_error` above 10 µm, a contact with this pad is in doubt |
| End of a track or line, slot, hole | Exact | Exact | None | None |
| Text on copper | Lines for each letter | A box around the text | None nearer | None |
| Filled zone, also with round corners or arcs | The points of the filling in the file | The same points | None | None. KiCad fills the zone again after the route |

KiCad sometimes reports nothing for copper that is too near to an arc or a circle. The router is then stricter.

A project with a large `max_error` has a large margin. With 0.1 mm, new copper stays 0.1 mm farther from each curve than the rule says.

### Own copper and the check

The search and `cp_route_board_check` have different calculations. The check must accept each piece of copper that the router makes. A refusal takes the result of all nets, so it is a fault of the router. `unit_route_pairs` puts new copper at the smallest permitted distance of each row and asks the check.

### Solder mask

An opening of the solder mask that is drawn on the board is closed for nets that have no copper in it. KiCad reports copper of two nets in one opening. `mask_clearance` is the distance to it.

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
| `work_limit` in the result | The largest number of steps, or 0 for the usual limit. See [Limit of the work](#limit-of-the-work). |

The caller says which pads and tracks are already connected: they have the same group number. The router connects all groups.

The result is `CP_ROUTE_COMPLETE`, `CP_ROUTE_PARTIAL` or `CP_ROUTE_REFUSED`. The router checks all sizes and values before it uses its memory. It refuses a wrong value or a scene above a limit, and names it in `detail`.

In case of doubt, no result is a success:

- A structure of zeros is a refused call. The number of missing connections of a refused call is `CP_BOARD_NONE`, not 0.
- `CP_ROUTE_COMPLETE` needs a measurement of each connection: its clearances, and its two ends on the copper of two different groups.
- `CP_ROUTE_NO_WAY` and `CP_ROUTE_END_CLOSED` need a complete search on the finest grid that still applies. Without it, the reason is `CP_ROUTE_WORK_LIMIT`.

The router changes nothing in the scene. The caller decides what to do with the new tracks and vias. When a later step fails, the caller still has the result.

## New copper

- A track is horizontal, vertical or at exactly 45 degrees. Two tracks of one connection meet at 135 degrees or more.
- A track goes exactly to the middle of a pad or via. At a track of the net, it can end at each place on it.
- A track has the preferred width. Where there is no space for it, it has the smallest width of the rule. It never has less.
- A new via goes through all layers. The rule for holes counts for each net, also for two vias of the same connection.
- The clearance to an item is measured from its real shape, also when that shape is a polygon. An item has a larger clearance when its own value is larger than that of the rule.
- This part moves and removes nothing. [Own tracks](#own-tracks) has the part that does.

The same input gives the same tracks, vias and explanation. There is no random number, so there is no seed.

`cp_route_check` measures tracks and vias against a scene and gives the first violation, with the measured and the necessary distance. It uses the [exact distances](copper-geometry.md) and nothing from the search. A track below the preferred width but not below the smallest width is no violation. The function first checks the scene and the rule. When it does not accept them, or when there is no copper to measure, it returns false, and the fault is `CP_ROUTE_FAULT_NOT_CHECKED`. It does not look at the connections. The router measures each of its own routes with this function. A route that fails is never in the result.

## Own tracks

The router can remove tracks and vias that it made before, to make a way for a new net. It then routes the removed nets again. The comments in `engine/src/route_record.h`, `route_own.h` and `route_move.h` are the reference. No command uses this part yet.

### The record

KiCad has no place for the information "a router made this track". So the router writes a record beside the board. The maintainer decided this. For `panel.kicad_pcb` the file is `panel.routes.json`:

```json
{"schema":"copperline.board-routes.v1","router":"1","board":"panel.kicad_pcb","routes":[
  {"net":"A","request":{"pads":["R1.1","U2.7"],"width":250000,"min_width":0,"layers":["F.Cu"],"no_vias":true,"via_in_pad":false},
   "tracks":[{"uuid":"5a0c...","layer":"F.Cu","from":[5000000,8000000],"to":[15000000,8000000],"width":250000}],
   "vias":[{"uuid":"77d1...","at":[9000000,8000000],"size":800000,"drill":400000}]}]}
```

All lengths are in nanometres. `request` is the request of the caller. Empty lists and the value 0 mean "not given". The router uses the request again when it moves the net.

The board and its record change in one [transaction](transactions.md). `cp_board_save_preview` puts both files in one preview, and the digest of the preview has both. If a call stops between the two files, no track of a person becomes own: a track is own only when the two files agree about it.

The router reads the file strictly. A member that is unknown, missing, doubled or wrong makes the complete file invalid. Then nothing is own, and `cp_route_record_reason` has the reason:

| Reason | Meaning |
| --- | --- |
| `no_record` | There is no file. This is usual for a new board. |
| `record_unreadable` | The file cannot be read now, or its name is a link or a directory. |
| `record_other_schema`, `record_other_router` | Another version of Copperline made the file. |
| `record_other_board` | The file has the name of another board, for example after a person renamed both files. |
| `record_invalid` | The content is wrong. |
| `record_too_large` | The file is above a limit. |

Only a good record, or no record, can get a new content. With `record_unreadable`, `cp_route_plan_run` refuses the call, because another program can have the file open for a moment. Close that program, and try again. In each other case the file stays as it is, and the router does not record its new tracks. They are then the work of a person. Delete the file to start again.

The UUID of a new track comes from the text of the board and the number of the track, with a label that only the router uses. When a person puts an old board back and keeps the new record, an edit of that person never gets the UUID of an own track.

Copy a board without its record. The tracks in the copy are then the work of a person. If you copy both files and keep the name of the board, the tracks in the copy are own, because all values agree.

### When a track is own

A track or via is own only when all these rules apply:

- Its UUID is in the record one time and on the board one time. All objects of the board count.
- Its kind, net and all values are equal to those of the record.
- It has no lock.
- It has no property that the router does not write, for example an opening of the solder mask or a user setting for the via.
- It is in no group.

If a person changes, locks, groups or copies an own track, it is the work of that person. The next record does not have it any more. `CpRouteOwn.lost` has the number of these objects for each reason. KiCad 10.0.9 keeps the UUID and all values when it saves a board without a change, so the tracks stay own.

### How a net moves

`cp_route_plan_run` gets a list of nets, and routes them in their order:

1. It searches for a way with all copper in its place. When it finds one, nothing moves.
2. It looks for the objects in the way. If all of them are own copper that can move, it removes all own copper of these nets. It reads the board again without this copper. This search uses only the smallest region around the two nearest ends. When the only way is a detour outside of this region, the router can name a track of a person, although a move of own copper would give a way. The net then stays open, and that answer is correct.
3. It routes the requested net, and then each removed net with its requests from the record. A removed net can move more own nets. Each net moves at most one time in a change.
4. It checks all copper with `cp_route_board_check`, as for a new net.
5. It keeps the change only when the requested net has fewer missing connections, and no other net is worse. If not, all is as before.

"Not worse" has these parts. No net has more missing connections, with and without the zones. Two pads that were connected are still connected. There is no new doubt about holes or unused copper. At the end, the plan compares the board one more time with the board before the call. If that comparison fails, there are no edits (`not_checked`).

A new track can still cut a zone, with `through_zones` or when the zone has no filling in the file. A move can have the same effect without a new track near the zone: where own copper goes away, a zone can grow and take the place of another zone. KiCad fills all zones again after the call, and the check cannot say which copper they then have. So `CpRoutePlan.cut` names each net with a zone that can lose copper.

The rule for this list is an upper bound. It does not calculate the filling of KiCad. It has one distance for the complete board, the margin. We derived it from the zone filler of KiCad 10.0.9: copper that is farther from the outline of a zone than the margin does not change the filling. [A zone with a hatch, and an outline with a very flat arc](#zones-without-a-margin), have no margin. The outline includes its arcs: the router measures to points on each arc, and the lines between them are at most 1 µm from the arc. The margin is the sum of these values:

| Value | Reason |
| --- | --- |
| The largest of all clearances and thermal gaps of the board: net classes, minimum of the board, pads, footprints, zones, holes | KiCad keeps one of these distances between a zone and copper. A zone without a thermal gap in the file counts as 0.5 mm |
| The largest minimum width of a zone | KiCad removes parts that are thinner. It can remove such a part when copper changes beside it. KiCad also uses this width in its own test for two zones |
| Two times the largest corner radius of a zone | With a setting of the project, the filling can go outside of the outline at a corner |
| Three times `max_error`, at least 5 µm each | KiCad makes lines outside of a curve |
| 0.02 mm | Rounding, and the lines in place of an arc |

With the default values of KiCad and no other value, the margin is 0.785 mm.

**One large value on the board has an effect on all zones.** It makes the margin larger for each zone, also for a zone far from the object with this value. Then more nets are in the list, and fewer are complete. A reviewer measured this with the version `961a1793` on 15 boards of 60 x 40 mm. Each board had four nets with their own zone, and the calls were for two other nets, about 3.5 mm or more away from the zones:

| One value on the board | Nets with a zone that are complete | Routed nets that are complete |
| --- | --- | --- |
| None | 240 of 240 | 114 of 120 |
| One pad with a clearance of 2 mm | 240 of 240 | 114 of 120 |
| One pad with a clearance of 5 mm | 192 of 240 | 101 of 120 |
| One pad with a clearance of 8 mm | 146 of 240 | 90 of 120 |
| A net class with a clearance of 5 mm, and one pad of it | 180 of 240 | 113 of 120 |

A routed net can also be open because the pad with the large clearance is in its way.

#### Zones without a margin

In these cases, all changed copper on a layer of the zone counts, at each distance. A new track of the net of the zone counts too:

- All zones, when the project has custom rules, or when a value cannot be read.
- A zone with a hatch. KiCad makes a ring and spokes at a via of its net, also when the via is outside of the zone. They can be the only connection of the zone, and their reach has no simple limit. So own tracks and vias on a layer of such a zone also keep their net in its place, and not only those at the zone.
- A zone with a very flat arc in its outline. KiCad keeps the center and the radius of an arc in 32 bits. When x or y of the center is more than about 2.147 m from the origin, or when the radius is more than about 2.147 m, KiCad calculates another outline. For a far center, it can be some millimetres away. For a large radius, a reviewer found up to 0.65 mm. The router uses 2.147 m for each of these values, which is 0.48 mm less than the largest value of 32 bits. Three points on a line, and a circle as one arc, count as such an arc too.

Changed copper is:

- Each new track and via, and each own track and via that goes away.
- The copper of each pad and via with `remove_unused_layers`, on all its layers, when its net has other changed copper. KiCad can bring this copper back or remove it.
- The box of each zone that changes. A zone changes when changed copper is nearer than the margin, or when its net has other changed copper.

A net is in the list when changed copper is nearer to one of its zones than the margin, or at each distance for a zone without a margin, also when the copper has the same net. There are two exceptions. A new track does not cut a zone of its own net, when the project has no custom rules. A zone with a lower priority does not cut one with a higher priority. A new via has no exception.

This rule is wide: most of these zones stay as they are. But no net in the list is complete. Its answer is "not checked" or "open". The doubt is `CP_ROUTE_DOUBT_ZONES` when there is no other doubt. This is so for a net of this call, also an earlier one, for a moved net, and for each other net of the board. `cp_route_board_answer(&plan.work, &net)` gives the answer for a net without a request. Fill the zones in KiCad and look at these nets, also for the warning `isolated_copper`. A net without a zone is never in the list.

After `cp_route_plan_run`, "complete" promises two things:

- Tracks and vias connect all pads of the net.
- No zone of the net loses a connection to a pad because of the call, when KiCad fills the zones.

A part of a zone without a connection to a pad is not in this promise. KiCad keeps all parts of a zone when none of them has a connection. When new copper of the net connects one part, KiCad can remove the others. A via in such a part then loses its zone, and the net can be missing in `cut`. The net is not complete before or after the call, because this via has no connection to a pad.

`cp_route_board_run` and `cp_route_board_check` without a plan do not have this list, and `CpRouteNetFacts.cut` is always false there. So a net can be "complete" although new copper cuts its zone. This is so with `through_zones`, and also for a zone without a filling in the file.

The router never moves these objects: the tracks and vias of a person, locked objects, zones, drawings and footprints. The own copper of a net also stays in these cases:

- The net is not completely connected before the call. The check does not see each connection that KiCad makes. For example, KiCad connects a net through a track without a net. So a move could break a connection, and no answer would show it.
- A name in one of its requests is not on the board, or two pads of the net have this name.
- The net has a teardrop. KiCad makes it from the old track.
- Own copper is at a zone of the same net, on one of its layers. The zone can need this copper for its connection, and the check does not count zones. KiCad would report a zone without a connection only as the warning `isolated_copper`. The complete outline counts, also its holes and the places without filled copper, because the filling can be old. So a net with a plane over its own tracks does not move. For [a zone without a margin because of a hatch or a flat arc](#zones-without-a-margin), own copper at each place on its layers counts.
- Copper of the net touches copper without a net, for example a drawing or a track. KiCad connects it with the net, and the check does not count that. The same is true for copper of another net.
- No router can connect the net, for example because it has a net tie.

New copper of the same call can move too. So the order of the nets is less important.

`cp_route_plan_edits` gives the edits: first the deletions, then the new objects. `cp_route_plan_record` gives the new record. It needs the batch, because the batch gives each new object its UUID.

The same board, record and requests give the same edits. A UUID comes from the batch and depends only on the content too.

| Limit | Value | At the limit | `CpRouteTask.limit` |
| --- | --- | --- | --- |
| Nets that one change removes | 24 | The change is not kept | `CP_ROUTE_LIMIT_NETS` |
| Changes for one net | 8 | The net keeps its last good state | `CP_ROUTE_LIMIT_ROUNDS` |
| Times that a call reads the board | 512, or `open_limit` | The next changes are not kept | `CP_ROUTE_LIMIT_OPENS` |
| Work for one net with all its changes | 4 times [the limit of a search](#limit-of-the-work), or `work_limit` | The change is not kept | `CP_ROUTE_LIMIT_SEARCH` |
| Corners of zones, and points of their arcs, that a call compares with copper | 67,108,864 | The nets of the other zones stay, and `cut` can name more nets | |
| Size of the record | 16 MiB, 4,096 routes, 65,536 objects and 65,536 names | `limit_exceeded`, and nothing is written | |

An open net with a `limit` can have a way. Call the router again for this net, or give it more work. The limit of 512 is for the complete call, so each later net that needs a change has the same reason. Then use one more call for these nets.

When a net has no way, the answer is "open", and `blockers` has the objects in the way. An old track of a person is then an object of the board, and the router does not touch it.

A move needs more time than a search, because each change reads the board again. A reviewer measured it with 500 parts, 2,000 pads and 200 own nets, on one layer without vias, in WSL while other programs used the computer. A net that moves others needed 0.48 s in the median and 1.1 s at most (13 nets). So a move is above the limit of 100 ms in the [specification](specs/2026-12-22-phase-2-pcb.md). A call with 60 nets needed 51 s, and a call with 240 nets needed 119 s and reached the limit of 512.

Outlines with many arcs need time too, because the router makes the points of each arc again for each new track near the zone. We measured one call for 64 nets beside 10 round zones with 2,000 arcs each, 9 times, in WSL while other programs used the computer. The median of the processor time was 4.7 s for `961a1793`, 5.0 s for `e21b8bd1` and 4.4 s for this version, with values from 3.2 to 6.7 s in each. A reviewer measured another board with such zones: 3.2 to 3.5 s for `961a1793`, and 4.3 to 4.7 s for `e21b8bd1`.

A command that uses this part must stop when a person interrupts it. The functions of the router do not look at `cp_platform_interrupted` yet, and one call can need about two minutes. So the command needs a stop request in the plan, or it must route a few nets in each call.

## A net without a way

A partial result has the connections that are complete, and for the shortest missing one:

| Field | Content |
| --- | --- |
| `partial_track`, `partial_via` | Where the best part of this connection starts in the arrays. It goes from one end to the place that is nearest to the other. The search tries both ends and keeps the better part. |
| `open_from`, `open_to` | The two ends that have no connection |
| `blockers` | The objects in the way. It is one possible set, and the search goes through as little copper as it can. When the first set is not sufficient, it adds more objects. |
| `blockers_known` | True when the list is an answer: the router ran again without these objects, and it connected the two ends. The list is then empty only for `CP_ROUTE_NO_LAYER`. False when nothing is proved, and there can be objects in the way. The list is then empty, or it is full and `more_blockers` is true. |
| `reason` | See the next table |
| `step` | The grid of the search that gave the reason |

| Reason | Meaning |
| --- | --- |
| `CP_ROUTE_END_CLOSED` | No track of the smallest width can leave the pad, via or track, also on the finest grid. |
| `CP_ROUTE_NO_WAY` | Other objects close each way, also on the finest grid. |
| `CP_ROUTE_NO_LAYER` | The rule closes the way: the two ends have no layer in common, and the rule has no via or no track on their layer. There is no object in the way. |
| `CP_ROUTE_REGION` | The way can be outside of the largest region of the search. |
| `CP_ROUTE_WORK_LIMIT` | A way can exist, but the router cannot find it. This is also the reason when nothing shows a different one. The work is at its limit, the memory is too small for the finest grid, the arrays for the result are full, or each way that the search found has two vias too near to each other. |
| `CP_ROUTE_CHECK_FAILED` | The measurement refused a route. This is a defect of the router. |

The router never makes a width or a clearance smaller to finish a net.

## How it works

1. It takes the two groups that are nearest to each other, and a region around them.
2. It puts a grid on each layer and marks the points and lines that are too near to an item. The marks come from the exact distance to the real shape, for the preferred width, the smallest width and a via.
3. It searches for the cheapest way with the A* method. Length, corners, vias and narrow tracks have a cost. Short lines at 45 degrees connect a pad that is between the points of the grid. The outline of a zone can have thousands of sides, so its sides are in a list for each strip of the board, and only the near ones are measured.
4. It makes the way shorter and removes corners. Then `cp_route_check` measures the new tracks and vias.
5. If there is no way, it searches from the other end, on a finer grid, and in a larger region. The steps of the grid are 0.1, 0.05 and 0.025 mm.
6. When a coarser grid has no way out of a place, a simple and faster search looks at this place on the finest grid. It visits each point that new copper can reach. Only when this grid is closed too, the router says that there is no way.
7. The new copper joins the two groups, and the router takes the next pair.
8. When a connection stays open, a search through the items proposes the objects in the way. Then the router connects the net again on a copy of the scene without them. If the two ends stay open, the search adds more objects. After four sets, the objects are not known. The copy and the copper of this proof need space in the memory and in the arrays of the caller.

## Speed

Measured on 2026-12-28 on one core of an Intel Core i9-10850K with GCC 13.3.0 in WSL 2, while other programs used the computer. The synthetic board has 100 × 100 mm with 500 parts, 2,000 pads, 500 nets of four pads and two layers. We routed 490 of the nets, one after the other. Each net has the copper of all nets before it as an obstacle. Each value is the largest of three runs. The limit in the [specification](specs/2026-12-22-phase-2-pcb.md) is 100 ms for 95 of 100 local nets.

| Pin distance | Pad width | Median | 95 of 100 below | Longest | Nets without a complete route |
| --- | --- | --- | --- | --- | --- |
| 0.8 mm | 0.44 mm | 6 ms | 15 ms | 122 ms | 3 |
| 0.5 mm | 0.28 mm | 6 ms | 27 ms | 105 ms | 62 |

The proof for the objects in the way needs time only when a net stays open. At 0.5 mm, 95 of 100 nets needed up to 22 ms without it, in the same three runs.

The nets without a complete route are those that earlier nets have closed. This table is for the search without the [move of own tracks](#own-tracks). `unit_route_speed` measures the first 100 nets at 0.8 mm, and ten nets with a closed pad, in each test run. It uses 20 nets and a limit of 1,000 ms in a build without optimization.

### Limit of the work

A call ends after a fixed number of steps, and not after a time. On a KiCad board, the steps for the connected parts and for the unused copper of the net are in this number too. So the result does not depend on the computer or its load. The limit is 1,073,741,824 steps (`CP_ROUTE_WORK`). `work` has the number that was used. A step needed 1.5 to 3.7 ns on the computer above, so a call needs up to about 2 to 4 s. The scene of 5,000 large items that needed 14 to 19 s before now ends after this time.

At the limit, the result keeps the connections that are complete. The reason is `CP_ROUTE_WORK_LIMIT`, and it never says that there is no way.

### Speed on KiCad boards

One net of a KiCad demonstration board was removed and routed again, on 14 boards. A local net has a distance of at most 20 mm between its ends. The computer is the one above, and each number is for one core.

| Zones of other nets | Local nets | Median | p95 | Largest |
| --- | --- | --- | --- | --- |
| No obstacle (`through_zones`) | 333 | 2.2 ms | 44 ms | 537 ms |
| Obstacle | 333 | 11 ms | 313 ms | 1,802 ms |
| Obstacle, only the 262 nets with a complete route | 262 | 9.5 ms | 62 ms | 708 ms |

With more load on the computer, an earlier run needed up to two times as long: 81 ms, 560 ms and 118 ms at p95. These times are from the version before the correction of curves and holes. The work of this version on the same 988 nets is 0.1 % more. With much load, both versions needed about the same time at p95: 81 ms now and 99 ms before with `through_zones`. A net with 3,900 vias without copper on 12 of 14 layers needs 0.54 s. So the limit of 100 ms at p95 holds only with `through_zones`. Use this option when KiCad fills the zones after the route. With filled zones as obstacles, a net often has no way, and the proof of that needs most of the time.

## Limits

- It never moves the work of a person. It moves its own tracks only by the rules in [Own tracks](#own-tracks).
- The record is one more file of the project. A project with 256 files has no space for it, and the preview is refused with `limit_exceeded`. The name of the record must have the letter cases of the board name: on Windows, the program reads `P.routes.json` for the board `p.kicad_pcb`, but each save gives `record_changed`.
- It routes one net at a time, and does not know pairs, lengths or impedance. [Issue #67](https://github.com/Gopalzz-work/copperline/issues/67) has these.
- An opening near the limit of the finest grid can stay unused. It is then reported as closed. A grid starts at one end of the connection, so the two ends have different lines. A straight opening with 0.025 mm more space than the smallest track needs has a line of each finest grid. The router finds such an opening, or says that its memory or its region is too small. With less space, the grid of one end can have a line there while the grid of the other end has none, and the router can use the second one as its proof.
- The order of the ends, the items and the points of a shape can change the outcome near this limit. The same input in the same order always gives the same result.
- The largest region of the search goes beyond the two ends by eight times their distance, and by at least 32 mm.
- At a pad, a via or an existing track, the angle to a new track can be less than 135 degrees.
- It connects only the ends that the caller gives. A thermal via or a wide area of copper needs a caller that asks for it.
- A net needs more time when it has many large items around it. It can then reach the limit of the work, also when it has a way.
- A group with areas of more than 65,536 places of the grid can end with `CP_ROUTE_WORK_LIMIT`, although it has a way.
- The region of a search is around the two nearest ends of two groups. When they have a way only from ends that are far away, the reason is `CP_ROUTE_REGION`.
- The list of objects can be unknown when the nearest end of a group is an area that is narrower than the smallest track. The search for the objects starts at the nearest ends. This also happens when another end of the group has a way.
- In a scene of shapes, it can put a via in the middle of a pad. An area without vias on the pad prevents that. On a KiCad board, the router adds this area.
- At most 131,072 items, 2,048 ends and 64 groups in one scene, and widths and clearances of at most 20 mm.
- A curve on copper is 128 items or more, so a board can have about 1,000 of them. A board with more items is refused with `limit_exceeded` before its objects are compared.
- The comparison of the objects of a board (`cp_route_board_open`) is not in the limit of the work. It usually needs less than 1 s. It needs much more when very many curves are all over each other: a board with 1,000 of them needed 47 s, and another one needed 188 s on a computer with much load.
- The check has a limit for the comparison of copper with one net on one layer. An arc track has about 60 pieces there. A board with 200 arc tracks in one net on one layer was accepted, and one with 300 was refused (`limit_exceeded`). With 50 nets, 400 such arcs were accepted.

On a KiCad board:

- A new via always is the via of the net class. The request has no size for it.
- A net with more than 64 separate parts needs the names of its pads. A net with more than 8,192 pieces of copper is refused.
- When a net has more copper than ends, some tracks are no start for the search. A missing way is then no proof, and the reason is `CP_ROUTE_WORK_LIMIT`.
- The openings of the solder mask around the pads of other nets are not known. A track beside such a pad can be in its opening when the mask has a larger expansion than the clearance.
- Texts on a mask layer are not known.
- A distance between two old objects that is too small is not examined, except for a contact. The same applies to a contact with a copper text. Usually, KiCad reports it before the route too. One case is different: a drawing without a net touches copper of more than one net. The new copper can change which of these nets KiCad gives to the drawing. KiCad can then report a new error between the drawing and another old object, also when the net of that object is complete here. Read the DRC after the route.
- The zones that KiCad fills again can have less copper or more parts. Copperline does not calculate that.
- The router uses the areas of the job. They are a little larger than the real copper of drawings, texts and arcs. A place at the limit can stay unused.
- The check needs a job without unlocked tracks (`keep_tracks`), because it looks at the board without them.

A complete net can still cause these reports of KiCad. The answer does not name them, so read the DRC after the zones are filled:

- `solder_mask_bridge`: an opening of the mask already has copper of the net, and the new copper goes near other copper in it.
- `starved_thermal`: a new track takes the place of a spoke, so a pad in a zone has too few of them.
- `clearance` between two zones: the fillings that KiCad makes can be 0.1 µm nearer to each other than the rule. No new track or via has a part in this.
- A plane that is cut: with `through_zones`, a new track can divide the zone of another net. Ask for the answer of that net too: it is "not checked" with the doubt `CP_ROUTE_DOUBT_ZONES`. The answer for the routed net does not name the plane.
- A violation of a custom rule. The doubt `CP_ROUTE_DOUBT_RULES` says that the project has some.

## Evidence

| Check | Result |
| --- | --- |
| Random boards with pads, tracks, polygons, holes, areas and mazes of narrow openings | The test measures each result with its own calculation of clearance, width, angle and connection. 1,300 boards have no difference. |
| Nets without a way | On the same boards, a separate search on a grid of points found no way for each missing connection. Its points are 0.05 mm apart, so it does not see each narrow opening. Without the named objects, the router connected each of these nets. |
| Lists of objects | `unit_route_lists` has its own boards, distances, connections and search. On 25,000 boards, 16,667 of them mazes with openings near the limit and pads that are not on one grid, 13,710 nets stayed open. 13,269 of them had a list, and the router connected each of them without the listed objects. The other 441 had no common layer. No list was unknown, no result had a violation or a wrong connection, and no net was refused that has a way with 0.036 mm of space for its middle line. Before the proof, 57 of these lists were wrong. These boards have one point for each end, no areas as ends, no items of the own net and much memory, so they cannot show when a list is unknown. |
| Lists of objects, by an independent reviewer | Another generator with 38,000 scenes, also with areas as ends, own items, small memory and small arrays (version `705381fa`). 26,230 lists had objects, and none was wrong. 1,005 lists were unknown, most of them because of small memory or arrays, or more than 32 objects. |
| Narrow openings | Boards with one opening of a known size, which only the finest grid has. The router finds each one that fits into its memory, and never says that there is no way. |
| Violations | `unit_route_check` has the exact limit for each kind of item: at the limit, copper is permitted, and 3 nm nearer, it is refused. 10,000 random tracks and 10,000 random vias also have the same answer from the calculation of the test. |
| The same tracks everywhere | 40 random boards have a fixed check number in `unit_route_same`. GCC, Clang and MSVC on x64 give it. GCC on emulated ARM64 gave it for the version of 2026-12-23. |
| The same outcome in each direction | The scenes of the tests have the same outcome with x and y exchanged, and with the last corner and the last layer first. The board is then also at another place. |
| The marks of the grid | On 12 random boards, each mark of the grid agrees with the measurement of the single distance, for both widths and for vias, also beside new vias. |
| Programs of an independent reviewer | 2,730 more random boards have no difference in the clearances, corners and connections (version of 2026-12-27). On 304 small scenes, a separate search on a fine grid found no way where the router said that there is none. |
| Deliberate faults in the part for KiCad boards | We put 431 faults into the new code, one at a time: the scene, the distance of each pair, the margins of curves and arcs, the parts of a net, the unused copper, the contacts, the clearance of a group, the check, the answer, the edits, the limit of the work and the strips. A test fails for 380 of them. After the third review, we put in 19 more, for the opening of an arc, the least distances, the lines of a large arc and the limit of the items. A test fails for each of them. One of the first 431 gives the correct order by chance, and a second fault at the same place is found. By reading the code, we found that the other 50 only change the work or the time, are in a path that cannot happen, or are a second protection. |
| Deliberate faults | 1,048 faults were put into the code, one at a time. A test fails for 887 of them. By reading the code, we found that the other 161 have no effect, change only the speed or the length of a track, use more memory, or are in a path that cannot happen. One of them removes the call of `cp_route_is_joined`: the search never gives a wrong path, so only the test of the function itself finds a fault there. These numbers are for the version before the proof for the list of objects. For this proof and the other changes of that correction, 44 more faults were put into the code, and a test fails for 31 of them. Most of the other 13 only add work or change a number that measures the work. |

### On KiCad boards

| Check | Result |
| --- | --- |
| Random boards, first kind | 20,694 boards from a generator that shares no code with the tests. KiCad 10.0.9 filled the zones and ran its DRC on each result. After the last correction, the router gave the same file and the same answers on 20,663 boards, so their result of KiCad stays valid. KiCad examined the other 31 again. No complete net has a short circuit, a clearance fault or an open connection. |
| Random boards, second kind | 8,400 boards with about 11 drawings each, which touch pads and tracks. KiCad examined all of them, and none of the 17,083 complete nets has a fault. On 256 of these boards, the program before the last correction had 15 boards with a wrong complete net. So the comparison finds this fault. |
| Random boards, third kind | 5,700 boards where one more rule can decide: a hole clearance up to 0.6 mm, a hole distance up to 0.8 mm, narrow vias, clearances of pads and footprints, blind and buried vias, NPTH, slots, drawings, texts and lines on `Margin`. KiCad examined all of them, and none of the 19,657 complete nets has a fault. The next table shows how often each rule decided. |
| Old kinds | 1,200 more boards of the first two kinds, with the version of the third kind. No complete net has a fault. |
| Random boards, fourth kind | 3,600 boards with curves, arcs that are almost circles, round corners, drawings on holes, copper that KiCad removes, a `max_error` up to 0.1 mm, a hole clearance of 0 and wide vias. Of the 9,081 complete nets, none has an error with new copper, a short circuit or an open connection. On one board, KiCad reports 0.3999 mm between its own fillings of two old zones that need 0.4 mm, and one of these nets is complete. |
| New copper at the limit | 1,400 more boards of the fourth kind. A changed copy of the program puts tracks and vias at the smallest distance that the router permits, at 79,566 places. KiCad has no error at any of them. The version before this correction had 309 errors at 45,866 places on 800 such boards. |
| Own copper that the check refuses | 0 of the 3,600 boards of the fourth kind, and 0 of the 79,566 places. The version before had 473 refusals at its 45,866 places. |
| New errors between old objects | On 25 of the 35,994 boards of the first three kinds and 8 of the fourth, KiCad reports a new error between two objects that were there before the route. On these boards, the nets of these objects have the answer "open" or "not checked", except for the zone above. An independent reviewer found one board where the net of the old object is complete: a drawing without a net touches three nets, and it gets a different net after the route ([Limits](#limits)). |
| Unused copper near the opening of an arc | 1,800 more boards: 800 of the fourth kind, and 1,000 that also have arcs of more than half a circle with their opening near removed copper. A quarter of the second group has a round board edge with one flat side. KiCad examined 1,794 of them. No complete net (4,518) has a fault. The version before had a wrong "no way" near such an opening: with the correction, 60 more nets are complete. Three nets of one board that were complete in the version before (`331ab482`) are not complete any more, because a new route there makes the doubt `CP_ROUTE_DOUBT_RINGS`, as before curves and holes were corrected. At 30,423 places for new copper at the limit, KiCad has no error, and the check refuses none. |
| Compared with the version before curves and holes were corrected (`29bb83b4`) | On the same 1,800 boards, 74 more nets are complete, and 9 are not complete any more. Of these 9, 8 are open now. They are on 6 boards with a `max_error` of 0.1 mm: the margin of the curves closes their way, and KiCad has no error for the old route. The other one is "not checked" now: it has a pad on a drawn circle (an arc with equal ends) that the old version did not know. Without only this rule, each of the 9 nets is complete again. |
| Boards that the router refused | 197 boards have a short circuit before the route. |
| Stricter than KiCad | On 264 boards, a net is open for the router and connected for KiCad. |
| Demonstration boards | 17 boards with up to 60 nets each, one time with filled zones as obstacles and one time with `through_zones`. One board (`tinytapeout-demo`) has a short circuit, so the router refused it. On the other 16 boards, 799 nets were complete and 181 stayed open. In KiCad, no complete net has an open connection, and there is no new short circuit or clearance fault. |

For the third kind, 12 more programs routed each board. Each of them does not have one rule. When its result is different, the rule decided on this board. KiCad examined 35 or 36 of these different results for each program.

| Rule | Boards where it decided | Results without it that have an error in KiCad |
| --- | --- | --- |
| Clearance of a pad or footprint | 3,081 | 35 of 36 |
| The same, only where the job for Freerouting has a larger value | 1,127 | 24 of 36 |
| Hole of a new via to copper | 1,775 | 34 of 36 |
| New copper to a hole | 1,706 | 36 of 36 |
| Lines on `Margin` | 1,477 | 34 of 36 |
| Hole of a new via to drawings and texts | 788 | 22 of 36 |
| The same, only for texts | 298 | 0 of 36. The box around a text is larger than the text |
| Copper that gets a net | 98 | 31 of 36 |
| Layers of a blind or buried via | 1,144 | 0 of 36. Without the rule, the router is too strict |
| Class of a drawing, not that of the job | 695 | 0 of 36. Too strict |
| No net class for an NPTH | 44 | 0 of 36. Too strict |
| No distance between a slot and a new hole | 37 | 0 of 35. Too strict |

For the fourth kind, 7 more programs routed 1,600 of the boards. A different result is rare for most of these rules, and an error of a few micrometres is rarer. So the places at the limit in the table above are the better test for them.

| Rule | Boards where it decided | Results without it that have an error in KiCad |
| --- | --- | --- |
| Margin of a curve and of a round corner | 220 | 0 of 24 |
| `max_error` of the project | 190 | 0 of 24 |
| Arc with equal ends | 17 | 7 of 15 |
| Areas for the holes in the search | 7 | Not examined. Without them, the check can refuse own copper |
| A hole gives its net | 1 | 1 of 1 |
| Net class for a hole without copper | 1 | 0 of 1 |
| Arc that is a circle | 0 | - |

The comparison with KiCad finds only wrong copper. It cannot find a wrong "no way", because that is no error in KiCad. For that, there are the tests with their own search, and the table of pairs.

### Moves of own tracks

A script made random boards and called the router two times on each board. Between the calls, a "person" changed about a quarter of the own tracks: it moved, turned, widened, locked, copied, grouped or deleted them, or changed their net or layer. The script has its own calculation of the own tracks, and it compared all objects of the two board files. KiCad 10.0.9 filled the zones and ran its DRC before and after the second call.

| Boards | Moved nets | Result |
| --- | --- | --- |
| 1,800 boards with four to nine nets, sometimes with one zone without a filling | 580 | No object of a person changed. The list of own tracks was correct each time. Each moved net has the same or fewer missing connections in KiCad, and no complete net has an error. On 3 boards, a new track cut a zone that was the only connection of another net. The answer for that net is "not checked" |
| 600 boards of the fourth kind, with curves, holes, drawings and zones without a filling | 7 | As above. On 3 boards, a net that was open before has one more part, also because of a zone |
| 360 boards of the first row, where KiCad filled the zones and saved the board before the second call | 126 | As above, and no net is worse |

After each fifth board, the script repeated the second call. The board and the record were the same each time. In the first test runs, the script found two boards where a move made a net worse in KiCad. The net had a track without a net, which the check does not see as a connection. Since then, a net moves only when all its connections are certain.

A second script put zones of a person at the distance where KiCad starts to cut them: beside new tracks and vias, beside own tracks that go away, and beside pads whose copper comes back. Most zones are narrow, only 0.001 to 0.1 mm wider than the minimum width, with one or two connections to a pad. The boards have one to ten such zones, priorities from 0 to 4, zones with and without a filling, and zones that touch or are 0.2 mm apart. The script calculated the pads, tracks, vias and filled areas that are connected in KiCad 10.0.9, before and after the call, for all nets of the board. For 609 boards it also read the DRC.

| Program | Boards compared | Moved nets | Nets that lost a connection | Of these, with the answer "complete" | Of these, not in `cut` | Complete nets |
| --- | --- | --- | --- | --- | --- | --- |
| With an exact rule (`e8437746`) | 935 | 235 | 202 | 2 | 12 | 4,115 |
| With the margin (`961a1793`), the same boards | 935 | 235 | 202 | 0 | 0 | 3,842 |
| With the margin (`961a1793`), all boards | 4,034 | 1,051 | 827 | 0 | 0 | 16,559 |

The 4,034 boards have these kinds: 679 with default settings, 673 with `remove_unused_layers`, 662 also with clearances of pads and footprints, 678 with a `max_error` from 0.005 to 0.1 mm, 651 with all of these, and 691 with a custom rule for a clearance. The script made 4,320 boards. On the others there was no new copper, no zone, or the router refused the board. The boards are random and have two copper layers with tracks. They do not have arcs in the outlines, teardrops, zones with a hatch, pads with different copper on each layer, or parts of a real project.

The 691 boards with a custom rule cannot show a wrong "complete", because no net is complete with custom rules. They are only a test for `cut`. So the number of boards for a wrong "complete" is 3,343.

The table shows no fault on these boards, and not that no fault exists. A review then found two faults of `961a1793` that these boards do not have: an outline with an arc, and the ring of a hatch around a via. So we compared the version `e21b8bd1` on new boards with such shapes, all without custom rules:

| Boards | Compared | Moved nets | Nets that lost a connection | Of these, with the answer "complete" | Of these, not in `cut` | The same two numbers for `961a1793` |
| --- | --- | --- | --- | --- | --- | --- |
| Random boards as above, with new shapes | 1,960 | 252 | 361 | 0 | 0 | 0 and 0 |
| Variations of the two boards of the review | 1,500 | 500 | 666 | 0 | 0 | 395 and 395 |

The random boards are 636 with arcs of 90 and 180 degrees in the outlines, 337 with zones with a hatch, also beside own vias, 338 with pads with different copper on each layer, 330 with teardrops, and 319 with all of these and clearances of pads and footprints. The script made 2,120 boards. It drew the teardrops, and KiCad did not make them again. In 240 of them it also read the DRC. The random boards do not find the two faults in `961a1793`. Only the variations do: 500 round zones, 500 zones with a corner of 90 degrees and a radius of 14 to 30 mm, and 500 zones with a hatch, with different distances, widths and gaps. An earlier script, with larger zones at random places, found none of the faults of the exact rule.

The next review found two more faults: a spoke of a hatch at a via, and a very flat arc. Both are also in `e21b8bd1`. So we compared this version again, on new boards without custom rules:

| Boards | Compared | Moved nets | Nets that lost a connection | Of these, with the answer "complete" | Of these, not in `cut` | The same two numbers for `e21b8bd1` |
| --- | --- | --- | --- | --- | --- | --- |
| Zones with a hatch beside a via of their net that can move | 750 | 0 | 0 | 0 | 0 | 125 and 125 |
| Zones with a hatch beside a new via of their net | 250 | 0 | 0 | 0 | 0 | 0 and 0 |
| Flat arcs, also the board of the review | 150 | 0 | 26 | 0 | 0 | 26 and 26 |
| Random boards, all with zones with a hatch | 673 | 51 | 60 | 0 | 0 | 0 and 0 |
| Random boards with all kinds of the last table | 806 | 113 | 145 | 0 | 0 | 0 and 0 |
| The 1,500 variations of the last table | 1,500 | 0 | 233 | 0 | 0 | 0 and 0 |

On the 750 boards, `e21b8bd1` moved the net of the via each time, and 560 zones lost their connection. This version does not move this net, so these boards have no new copper, and the routed net stays open. Half of the 1,000 directed boards have the default values of KiCad. The others have other gaps, widths and sizes of the hatch. On the 673 random boards, which have their zones at the limit, 3,357 nets are complete, and 3,521 were complete in `e21b8bd1`. The moved nets are 51 and 52.

The last review found one more case of the flat arc in `83ac1a35`: the center is in the range, and only the radius is too large. We compared 500 more boards, with radii from 2.0 to 3.0 m, chords from 100 to 300 mm and arcs in all directions. On 342 of them only the radius is too large, on 100 the center is too far away, and on 58 both are in the range. A zone lost its connection on 118 boards. In this version, all of these nets are in `cut` and none is complete. In `83ac1a35`, 89 of them were complete and not in `cut`. On the 58 boards in the range, no zone had a connection to its pad before the call, so they show nothing about lost connections.

The comparison found one fault of this rule in its first form: with a custom rule `physical_clearance`, a new track cut a zone of its own net. The table is from the corrected version.

Three boards of a review are in `test_lost_zones`. In KiCad 10.0.9, each of their zones has copper at a pad before the call and none after it. The program `e8437746` called their nets "complete", and this version does not.

The next table has complete answers on 100 random boards with two calls each.

| Zones | Answers | `e8437746` | `961a1793` | `e21b8bd1` |
| --- | --- | --- | --- | --- |
| None | 1,034 | 1,023 | 1,023 | 1,023 |
| Ground plane on the back | 1,034 | 1,023 | 1,023 | 1,023 |
| Ground plane on both sides | 1,034 | 1,023 | 1,023 | 1,023 |
| Ground plane on the back, and the ground net is in the call (25 boards) | 288 | 247 | 247 | 247 |
| Ground plane on the back, and a zone for one of the nets | 1,034 | 868 | 866 | 865 |
| Zones for two of the nets, without a plane | 1,034 | 707 | 704 | 701 |

The zones of these boards have a thermal gap of 0.3 mm. With a larger value, more nets can be in the list. For zones without a hatch, this version has the margin of `961a1793` again.

The next table has 60 of these boards, where the zones have a hatch with the default values of KiCad. It shows the cost of [no margin for a hatch](#zones-without-a-margin). The number of moved nets did not change.

| Zones | Answers | Complete in `e21b8bd1` | Complete now | Moved nets before and now |
| --- | --- | --- | --- | --- |
| Ground plane with a hatch on the back | 622 | 611 | 611 | 3, 3 |
| The same, and the ground net is in the call (15 boards) | 167 | 139 | 139 | 9, 9 |
| Ground plane with a hatch, and a zone without one for one of the nets | 622 | 518 | 518 | 0, 0 |
| Ground plane with a hatch, and a zone with a hatch for one of the nets | 622 | 518 | 516 | 0, 0 |
| Zones with a hatch for two of the nets | 622 | 419 | 418 | 0, 0 |
| Zones without a hatch for two of the nets | 622 | 419 | 421 | 0, 0 |

A net with its own zone is often not complete when other nets are in the same call, because their new copper is near the zone. That was so before this rule too.

We also put 417 faults into the first version of this code, one at a time: 385 of them by a script that changes operators, values and statements. A test fails for 342 of them. A reviewer found four of the others that a test must find, and these have a test now. The rest change only the work, an error text or a reason, or read one entry too many inside the same memory, or are in a path that cannot happen, or are a second protection. We put 76 more faults into the rule for zones, the list `cut`, the limits and the UUIDs, and a test fails for 69. The other 7 change only the work or a reason, or need more than 512 readings or 8 changes. No test reaches these two numbers. A smaller `open_limit` tests the first one. A second reviewer found five of the others that a test must find, and these have a test now. Then we put 60 faults into the exact rule for the zones that can lose copper, and a test found 58. The margin replaced that rule. We put 54 faults into the new rule and the answers, and a test fails for 50. Two of the other 4 change only the work. One is for a text that the index refuses. The last one was for a class Default with a larger clearance than each net of the board, and it has a test now. We put 59 more faults into the code for arcs and into the margin with the thermal width. A test fails for 57. The other 2 have no effect: one changes an answer that is the same for an empty list of points, and one is for a text that the index refuses. After the last review, we put 36 faults into the code for zones without a margin. A test fails for each of them.
