# Routing with Freerouting

Copperline sends the ordinary nets of a board to Freerouting 2.6.0 and checks the session that comes back. It never applies a session without this check. [ADR 0013](adr/0013-split-routing.md) gives the reason for an external router. The ticket is T16 (#68). No command uses it yet: see [What is not here](#what-is-not-here).

## Parts

| Files in `engine/src` | Function |
| --- | --- |
| `dsn_board`, `dsn_build`, `dsn_edge`, `dsn_pad`, `dsn_shape`, `dsn_area`, `dsn_touch` | Make the job from a KiCad board |
| `dsn_rules`, `dsn_match` | Read the net classes of the KiCad project and find the class of a net |
| `dsn_job` | The data that the router gets, and its limits |
| `dsn_write` | Write the design file (DSN) |
| `ses_read` | Read the session file (SES). Refuse each unknown item, except in the parts `parser` and `library_out`: the reader skips them, because nothing uses them |
| `ses_check`, `ses_geom` | Compare the session with the board. Count the missing connections |
| `ses_space` | Find the unused copper that KiCad brings back, and new vias that are too near |
| `freerouting_run`, `freerouting_result` | Run the router and read its result file |

The caller supplies all memory. A job, a session and the result use whole nanometres.

## The job from a KiCad board

```c
cp_board_index_build(&index, &workspace, &error);
cp_dsn_rules_read(&rules, project_text, project_len, &error);
cp_dsn_rules_custom(&rules, custom_rules_text, custom_rules_len);
cp_dsn_board_job(&index, &rules, &request, &memory, &board, &error);
```

The request names the nets that the router must not get, and the layers for new tracks. Without a layer, the router uses each copper layer that the board does not call a power layer. `keep_tracks` keeps all tracks. Without it, the router can change the unlocked tracks and vias of its nets.

`cp_dsn_rules_custom` gets the text of the `.kicad_dru` file next to the project file, or `NULL` when there is no such file. Copperline and the router do not use these rules. The function only finds if the project has some, and the result of the route says it (`custom_rules`):

| Value | Meaning |
| --- | --- |
| `CP_DSN_CUSTOM_UNKNOWN` | The caller did not look for custom rules. This is the value without the call. |
| `CP_DSN_CUSTOM_NONE` | There is no such file, or it has only the version and comments. |
| `CP_DSN_CUSTOM_NOT_USED` | The project has custom rules, or a text that Copperline does not know. The route can break them. |

A command must show each value except `CP_DSN_CUSTOM_NONE` to the user. Only the DRC of KiCad checks the custom rules.

`cp_dsn_board_job` changes nothing on the board. Its result has the job, the use of each net and the number of zones that are not in the job. `pad_sources`, `wire_sources`, `via_sources` and `area_sources` have the object of the board for each pad, wire, via and area of the job.

### Net classes

The values are those of KiCad 10.0.9 for the same project: the order of the classes, the names and patterns, and the minimums of the board. A pattern with a form that Copperline cannot read in the same way is an error (`unsupported_net_pattern`). Examples are a list of nets, such as `D[0..7]`, and an expression that ends with an escape, such as `VCC\$`.

A pad or footprint can have a clearance of its own. The job uses it when it is larger than the clearance of the net class. It also applies to a hole without plating. When the copper ring of a pad or via is narrow, or a part of the hole is outside the copper, the clearance is large enough for the hole.

Some copper is an area in the job, not a pad or track: drawn copper, a pad without a position for a track, a locked track outside the board, and a hole in a layer without copper. New copper has the clearance of the net class of that copper to it, or its own clearance if that is larger. Copper without a net has the class `Default`. A drawing that touches copper of a net has at least the clearance of that net, also through other drawings, because KiCad gives it this net. This also applies to a drawing with a different net in the file. On a layer where KiCad can remove the copper of a pad or via, only the hole gives the net ([Copper that gets a net](local-router.md#copper-that-gets-a-net)). When a chain has more than 8 contacts in the wrong order, or the comparison reaches its limit of 268,435,456 steps, each drawing gets the largest clearance of the board, also when it touches nothing. The job is then stricter than necessary, and it does not say it.

KiCad draws a curve or a round corner with straight lines that can be on both sides of it. The outline of such a shape is wider in the job by this error: `max_error` of the project, at least 5 µm, and 0.5 µm more. When the setup of the board file has a larger `max_error`, the job uses that one. When the board edge has such a shape, the edge clearance is larger by the same value. [Shapes that are not exact](local-router.md#shapes-that-are-not-exact) has the table for all shapes.

### Locked tracks and vias

The router must keep a locked track or via. As in KiCad, each member of a locked group is locked, also in a group in that group. A tuning pattern is such a group. An arc is always locked, because the router has no arcs.

An unlocked track also stays when the router cannot make it again: it is on a layer without routing, or it overlaps an area without tracks, such as the box of a copper text. The same is true for a via in an area without vias. Without this, the router changes some of these tracks, and the check refuses the complete session.

A special via always stays, because the new vias have only a size, a drill and two end layers. These vias are special:

- A via with a back drill, or with different sizes on its layers.
- A via that loses its unused copper (`remove_unused_layers`).
- A micro via, and a via with a type that does not agree with its layers, such as a blind via from the first to the last layer.

The first two kinds are pads in the job, with their copper on each layer. They are in one more component after the footprints.

### Distance between holes

KiCad needs a distance between two round holes (`min_hole_to_hole`), also when they have the same net. Freerouting knows only copper. So each round hole that stays on the board has an area without vias: the hole of a pad with or without plating, a locked via, a special via, a via that stays in an area, and a locked via beyond the outline. A slot has no such area, because KiCad does not look at slots.

The router keeps the clearance of the net class between its copper and the area. So the area is as large as necessary for the via with the smallest sum of copper ring and clearance. A via with a larger sum then has a distance that is larger than necessary. Thus the router cannot put a via in a plated pad, except when the distance permits it.

An unlocked via in such an area stays, and then its hole has an area too.

### Other properties

A track or via that the router replaces loses its other properties: an opening in the solder mask, a cover or filling of the via, and teardrops. Lock it to keep them.

### Nets that stay with KiCad

The router does not get these nets. Their copper is locked. `uses` has the reason for each net.

| Reason | The net |
| --- | --- |
| `CP_DSN_NET_RESERVED` | Is in the request |
| `CP_DSN_NET_DRAWN` | Has a line, area or text of copper that is not a track, or a pad with drawn copper without a net on it. KiCad reports such a pad as an error |
| `CP_DSN_NET_TIED` | Is connected to another net by a footprint (net tie) |
| `CP_DSN_NET_PAD` | Has a pad without a position for a track, a locked track or via outside the board, a pad without plating that has copper on two or more layers, or an arc whose contacts KiCad possibly does not see (see [Distances](#distances)) |
| `CP_DSN_NET_TUNED` | Has a net class with a tuning profile. The profile has a track width for each layer, and the router has one width |

As in KiCad 10.0.9, a net has a tuning profile when one of its classes or the class `Default` has one. KiCad ignores the profiles in a project file with a version before 5. Copperline does not, so such a net also stays with KiCad.

### Boards that are refused

| Reason | The board |
| --- | --- |
| `invalid_route_outline` | Has no closed outline, or more than one |
| `invalid_route_layers` | Has no copper layer for new tracks |
| `unsupported_board_copper` | Has a text box, table, dimension, barcode or image on a copper layer, a copper text with a variable, an expression (`@{...}`), a tab, a line spacing of its own or a font that is not the KiCad font, or a pad or via with a counterbore or countersink |
| `limit_exceeded` | Has more than 32 copper layers, is too large for the memory, or has an item wider than 1 metre |
| `board_short` | Has a short circuit before the route (see below) |
| `limit_exceeded` | Is too complex: an outline with very many points, very many net class patterns or kinds of vias, or locked groups that need very much work or have more than 64 levels |

Copperline finds a short circuit (`board_short`) with the check that it makes before the router starts, so the router does not use its time. A track or via overlaps copper of a different net by more than 20 µm on one layer. The session record has one of the two nets. The router can sometimes repair such a board, but the person must correct the error in KiCad first. The maintainer decided this on 2026-12-27: Copperline refuses a board with an existing short circuit before the route, also when only unlocked tracks cause it. These contacts are not examined:

- A contact of two pads. The person who made the footprints decided that.
- A contact with a net that is not for the router, because such a net can be connected with purpose (net tie).
- A track over the unused copper of a pad, when it is not certain that KiCad has that copper.

The demonstration board `tinytapeout-demo` with its own tracks has 3 such errors in KiCad (`shorting_items`), so it is refused.

The work for one board has a limit (`CP_DSN_STEPS`). The largest demonstration board uses less than 1 % of it. A board that reaches the limit is refused after a few seconds.

### What the job does not know

**A command that uses this result must run the DRC of KiCad on the routed board before it reports success.** The check in the engine is the first barrier and not the only one. The router does not know these rules:

- Custom rules (`.kicad_dru`) and the layer `Margin`. A custom rule for the solder mask can also make a contact that Copperline does not know. `custom_rules` in the result says if the project has custom rules.
- The clearance of a drawn shape in a footprint, and a local clearance that is smaller than the one of the net class.
- The distance between the holes of two vias that the router makes or moves. Copperline counts such vias (`near_vias`), and the result is then never complete. KiCad reports them as `hole_to_hole`. Copperline also compares each new via with the round holes that stay on the board: those of pads, of locked vias and of special vias.
- The unused copper of a pad that KiCad brings back (see [Copper that comes back](#copper-that-comes-back)).
- Openings in the solder mask that are not part of a pad. A new track can go through one.
- The width of the thermal connections in a zone.

The job is stricter than KiCad in these cases:

- A drawn copper shape without a net is an area. A net with a pad under it stays with KiCad.
- The area of a copper text is larger than the text, and it can close a pad.
- A pad without a position for a track is an area.
- A zone with a hole in its outline is not in the job. The same applies to a zone that does not connect its pads (`connect_pads no`), also when a pad has a different rule of its own. `left_out_zones` is the number of such zones, and the router connects their pads with tracks.
- Two pads of a footprint with the same number are not connected, also when the footprint says that they are jumpers.
- Some contacts of arcs and of custom pads are not connections (see [Distances](#distances)).
- A pad without plating does not connect its layers. A net with such a pad on two or more layers stays with KiCad.

Freerouting ignores a track with an end outside the box of the outline. Such a locked track is an area in the job.

## What the router gets

- Generated names only: `l0` for a layer, `n3` for a net, `c1-7` for a pad. No name from the board is in the file. A net name can contain a quote or a bracket, and Freerouting gives some names a special meaning.
- Each pad at its place on the board, with its shape on each layer. Freerouting makes an octagon with fixed directions of an oval. That is much larger than an oval at, for example, 22.5 degrees. So an oval is a polygon with 16 sides around the real copper, at most 2 % of its radius larger.
- Locked tracks and vias with the type `protect`. Freerouting does not return copper with the type `fix`, so that type would hide a change.
- Nets that the router must not change, in a class without routing. All their copper must be locked. Copperline refuses a job where it is not.
- The layers for new tracks, as a list in each class. The layer type alone is not sufficient: Freerouting makes a `power` layer without a zone a routing layer again. A `power` layer with a zone is also in the list, and it stays without routing. Freerouting can draw a track there in the zone of its own net. When the layer is not in the list, that track has the width 0, Freerouting cannot write its result, and the outcome is `router_error`.
- The board outline, holes in the board, keepouts and copper zones. Each keepout has a name (`a0`), because Freerouting removes an area without a name when the centre of a surface pad with a net is in it. Do not add an area for the hole of a plated pad: the check then refuses a track to its centre.
- A net of its own (`u5`) for each pad without a net, in a class without routing. If not, Freerouting gives such a pad the net of a pad that it overlaps, and connects tracks to it. The clearance of these pads is that of `default_class` in the job. In KiCad that is the class `Default`.
- A clearance class for each pad and area that needs more than its net class.
- The clearance of the net class for areas without tracks or vias, and the larger of that and the edge clearance for holes in the board. KiCad has no clearance for such an area. A connection stays open when its pad is nearer to a hole than the edge clearance permits for a track.
- Coordinates in steps of 0.1 micrometres. The check permits a difference of 0.2 micrometres, also for an overlap of two nets.
- An origin near the board. Each point must be at most 600 mm from it in each direction. In our tests Freerouting lost the 0.1 micrometre step at about 700 mm.
- Unlocked tracks and vias. Freerouting can keep, change or remove them.

Copperline refuses a job before the router starts when a width is less than 1 micrometre, or when a class for the router has no via and the job has via types. In that case Freerouting uses a via of its own choice.

It also refuses these pads and areas:

- The position of a pad is not inside its copper on each layer (`invalid_route_pad`). Freerouting moves the centre of such a pad, so the check does not know where a track to the pad ends. The caller can use a different point in the copper as the position.
- The position of a pad is less than half the track width of its class from the edge of the board or a hole (`invalid_route_pad`). Freerouting ends a track in that position, and its round end would leave the board. This is usual for castellated pads. Use a position farther inside the pad, or exclude the net. Pads of nets with one pad, and of nets that are not for the router, can be anywhere. The layer of the pad makes no difference, so this can also refuse a pad on a layer without routing.
- A wide line with more than two points. Freerouting makes one large area of it. Use a polygon, or one line for each part.

Two default settings of Freerouting break the rules of the net classes, so Copperline turns them off. `fallback_to_board_vias` uses the via of the first class for other classes. The strategy `continue-auto-neck` uses tracks of 150 micrometres when a connection stays open. Then a connection can stay open, but the session is not refused for this reason. Copperline also turns off the escape tracks for ball grid arrays, because they come back as locked tracks.

## What the check refuses

The board is unchanged after each refusal. The error names a reason, and the session record has the line and the net.

| Reason | The session |
| --- | --- |
| `session_locked` | Moves, changes, extends or removes a locked track or via, has a locked item that is not on the board, or puts copper of a different net on a locked item |
| `session_net` | Has an unknown net, or new copper on a net that is not for the router |
| `session_short` | Connects two nets, also through unused copper that KiCad brings back |
| `session_layer` | Has an unknown layer, or a track on a layer without routing where its net has no zone |
| `session_via`, `session_width` | Has a via that is not from the net class, or a track that is narrower than the net class. A via type or width that an unlocked item of the same net already has is accepted. The [local router](local-router.md) can permit a smaller width for a net (`cp_ses_check_permitted`). Without this permission, the check stays strict |
| `session_keepout` | Has a track or via in an area where it is not permitted. A track can go over an area with a clearance, such as the box of a copper text, while it is completely in a pad of its own net |
| `session_outline` | Has copper outside the board, when `drop_outside` is `false` |
| `session_placement`, `session_pins` | Moves a footprint or swaps pins |
| `session_design`, `session_area`, `session_syntax` | Is for a different file, has a copper area, or is incomplete or not known |
| `session_limit` | Is larger than the memory of the caller |

Freerouting can put copper over the edge of the board, near a pad at the edge or in a zone that is larger than the board. Such a track or via is never used. `drop_outside` in the job selects what happens to the rest of the session:

- `true`, as in the job from a KiCad board: the other copper is used. The result field `outside` is the number of tracks and vias that are not used, and the missing connections are counted without them. The outcome is never `CP_ROUTER_COMPLETE`.
- `false`: the complete session is refused with `session_outline`.

Ticket #68 asks for the second one. The maintainer agreed to the first one on 2026-12-23.

Freerouting can also draw a track on a power layer, in the zone of the net of the track. Copperline never uses such a track. The result field `zone_tracks` is their number, and the missing connections are counted without them. The zone usually makes the same connection, so the outcome can still be `CP_ROUTER_COMPLETE`.

Freerouting can join two locked tracks in line, split one, or add a short track from the end of a locked track to the centre of its pad. The check accepts this, because the locked copper stays the same. It examines 33 points on the centre line of such a short track, not its width. The short track is not part of the result. Freerouting does not return a locked track that has no length on the grid. The check accepts that too: the track stays on the board, and copper of a different net on it is still refused.

An unlocked track or via that stays at its place is accepted, also on a layer without routing or outside an area limit. The router did not make it.

An old track or via of a different net can be on the copper of a pad that KiCad removes, because nothing connects to it on that layer. The check accepts it only while it stays at its place and does not touch the hole. A new track there is a short circuit (`session_short`): a track of the net of the pad on that layer brings the copper back.

### Copper that comes back

A pad or via with `remove_unused_layers` has no copper on a layer where nothing connects to it. When the route connects it there, KiCad brings the copper back. Different copper can be in that place already, and the router does not know this.

For Copperline, such copper has one of three states on each layer:

- **Possibly there.** This is the usual state, before and after the route.
- **Not there.** This needs a proof: no piece of copper that can connect, and that goes through the layer, is near the pad.
- **There with certainty.** This needs a proof too. It is used only to refuse a session (`session_short`) or a board (`board_short`).

The proof for "not there" is simple and wide, so that an error in our knowledge of KiCad gives no missing copper:

- Copperline uses the box around all copper of the pad with its largest size, its hole and its back drill. A track or zone must be farther from this box than the margin. For a pad, a via or an arc, its own box must be farther away.
- The margin is 0.1 mm and the largest margin of the solder mask in the board file. KiCad also looks for contacts in the openings of the solder mask, and a track is wider there. The margins are `pad_to_mask_clearance` of the board and `solder_mask_margin` of each pad, footprint, track, arc and drawn shape. The 0.1 mm also contains the largest error of KiCad that we know: at a very small arc, it sees a contact that is 0.083 mm away.
- Copper of the same net can connect, and copper without a net. KiCad compares the missing net of two pieces as if it was one net. KiCad can give a net to a via without one, so each net can connect to such a via. All other copper of a different net must touch the pad.
- Drawn copper, copper texts, tracks outside the outline and pads that are areas can connect too. KiCad 10.0.9 does not use drawn shapes and texts for this decision.
- These forms have a larger box, because KiCad possibly sees them in a different way: a pad with a circle, an arc or a curve in its outline, a pad or via with a back drill, and an arc of more than half of a circle.
- A track is on one layer. A plated pad and a via go through all their layers. A pad without plating is on each layer in the file.

The proof for "there with certainty" is the rule of KiCad 10.0.9. A track, a via or a pad of the same net is connected to the pad, and it goes through this layer. The contact can be on a different layer. For a contact, a pad or via that can lose its copper on a layer has only its hole there. These pairs do not count: two pads of one footprint, and two pads that both can lose their copper. Two vias count, and also a pad and a via. A pad without plating is only on its first layer. An arc, a zone, an area and the forms with a larger box are never a proof. The contact must also be larger than the tolerance: 0.2 µm for a disc or a track, and 20 µm for a polygon.

Copperline compares the copper that is possibly there with the tracks, vias and pads of other nets on that layer, with other copper that is possibly there, with the areas for drawn copper, texts and holes, and with the edge of the board. It also looks for a rule area without vias (for a via) or without pads (for a pad):

- A certain contact that new copper makes is refused with `session_short`. The route does not have to change the other copper.
- Each other contact, and each distance that is too small, is counted. When the route can have changed something at this place, it is in `near_rings`, and the result is never complete. This is the case when one of the two pieces is new, or when a new track or via or a zone can connect to one of them.
- In each other case, the copper around the pad is the same as before the route. The count is then in `old_rings`. The board had this contact or distance before, so `old_rings` does not change the outcome. Without this difference, two demonstration boards could never be complete: `jetson-agx-thor-baseboard` (20 such pads) and `vme-wren` (111).

Zones of other nets are not compared, because KiCad fills them again with their distance.

**`near_rings` can be too high, and a complete route is then partial.** These are the usual causes:

- Two pads of the same net are nearer than the margin, and both can lose their copper. KiCad does not count this pair.
- Drawn copper or a copper text without a net is near the pad.
- A zone of the same net is over the pad. Copperline does not know if its filling comes to the pad.
- A custom rule permits a smaller distance. Copperline does not read custom rules. An example is the demonstration board `vme-wren`.
- The copper ring of a pad or via is narrow. The clearance then also includes the clearance of its hole.
- The area of a copper text is larger than the text.

This is the number of false counts that we measured, for the results where KiCad found no new error. Freerouting routed the boards, and the same session was checked with the rule before this change (`bc0f558a`) and with this one:

| Boards | Accepted sessions | False counts before | False counts now |
| --- | --- | --- | --- |
| 300 hard random boards, with pads that overlap, copper without a net and tracks over unused copper | 237 | 1 | 8 |
| 300 usual random boards | 214 | 2 | 2 |
| 13 demonstration boards, with and without their own tracks | 24 | 0 | 0 |

The 13 demonstration boards have no pad with `remove_unused_layers`, so this rule does not change them. `jetson-agx-thor-baseboard` has 466 such places and `vme-wren` has 4,370. With their own tracks, `near_rings` is 0 on both.

A refusal with `session_short` can be too strict when a custom rule permits the contact.

**What this does not know:** a custom rule in `.kicad_dru` can make the openings of the solder mask larger than each value in the board file. Copperline does not read custom rules, so it does not know that margin.

On 2026-12-27 we compared these decisions with KiCad 10.0.9 on 200,000 small random boards (seeds 0 to 199,999), before and after a random route. 52,141 of them had a session that the check accepts, or refuses only because of this copper. They have 1,344,668 layers of pads and vias that can lose their copper. KiCad gives a drawn line a different net each time it opens some of the files, so a second run can have some boards more or less:

| Item | Number |
| --- | --- |
| Copper in KiCad that Copperline did not know | 0 |
| Copper that Copperline called certain and KiCad did not have | 0 |
| Copperline said "possibly", and KiCad had no copper | 506,725 |
| Results without a count where the DRC of KiCad had a new error between two old objects. The DRC ran on 865 boards | 0 |

The boards have pads of all shapes with offsets, slots, padstacks, back drills, blind and buried vias, arcs, zones, rule areas, drawn copper and texts. All item types can be without a net, and the board, the pads, the footprints and the tracks can have a margin of the solder mask. Custom pads have lines, circles, arcs and curves. Pads can be without plating, at the edge of the board or castellated. The comparison does not use a pad or via at the same place as a different one (43,240 of them), or a board where KiCad changes the net of a track when it opens the file (3,504 boards). An earlier comparison did not have copper without a net, a margin of the solder mask and circles in custom pads. So it did not find three errors.

### Distances

`distances_open` in the result is `true` when the session has a new or changed track or via. Then KiCad must check the distances, also after `CP_ROUTER_COMPLETE`. Copperline knows only two of them: `near_vias` is the number of new vias with a hole too near to the hole of another via or of a pad, and `near_rings` is the number of pads and vias with copper that possibly comes back too near. `old_rings` is the same number for places where the route changed nothing.

**Always fill all zones again before each DRC, also when `refill_zones` is `false`.** These are the reasons:

- `refill_zones` in the result is `true` when new copper is in a zone or teardrop of a different net, or nearer to it than the clearance. New copper is a new or changed track or via, and also copper of a pad that comes back. The filling in the board file is then old, and different copper can be in it. With the old filling, KiCad can report errors that are not there, and miss a contact.
- When a route removed copper, a zone can become larger. `refill_zones` does not say this.
- A pad in the board file can have an old connection to a zone (`zone_layer_connections`), also when that zone does not exist any more. KiCad then has copper on that layer until it fills the zones again, and it can report a short circuit (`shorting_items`) that is not there after that. Copperline does not use this field, and `refill_zones` does not say this.

Copperline counts the missing connections from the copper. It does not use the count of the router. Freerouting also counts nets that it was told to ignore.

Two pieces of copper of one net are connected when they overlap, as in KiCad 10.0.9. The end of a track does not need to be in the other copper. On a layer where KiCad removes unused copper, only copper that touches the hole is connected to a pad or via.

A connection that KiCad does not see would make a result complete by mistake. So Copperline counts only the connections that KiCad sees with certainty:

- The overlap must be larger than the tolerance: 0.2 µm for tracks, vias and round pads, 1 µm for an arc and 10 µm for a polygon. For two pads that are polygons, one point must be so deep in both: a corner, or the centre of the common part of their boxes. Two upright rectangles are also connected when they have a part of a side in common, because their coordinates are exact. We compared 200,000 such pairs with KiCad: it sees each contact, and none with a space of 1 nm.
- KiCad 10.0.9 does not see each contact of an arc. It sees each contact with a track. At a pad or via, the centre line of the arc must go through the edge. At an upright rectangle this is not sufficient, so an arc is never connected to one here. Two arcs must have the same end.
- Of a pad with a circle, an arc or a curve in its outline, and of a pad or via with a back drill, only the position is known to be in the copper. A track must be on it.
- A net with an arc of more than half of a circle stays with KiCad, because KiCad also misses contacts of such an arc with a track. The same applies to a small arc of almost half of a circle (its ends are less than 1 mm apart).

In the same comparison, 7,061 results had no open connection in Copperline. KiCad had one on 3 of these boards, but they have a short circuit before the route and are refused with `board_short`. KiCad had none on all others. Before this rule, KiCad had an open connection on 21 of 8,418 such boards.

Thus Copperline can report a missing connection that KiCad does not have, for example where an arc ends in a rectangular pad. The result is then partial. Use a short straight track there. This was so on 1,681 of these random boards, which have many arcs and custom pads. The demonstration boards with their own tracks have no such connection.

As in KiCad, each separate piece of copper of a net is a missing connection. A locked track or via that touches nothing is such a piece, also when all pads are connected. The router does not always connect it.

Only the nets for the router are examined. `nets` is their number, and `skipped_nets` is the number of the other nets with two or more pads. A job without a net for the router is an error (`no_nets`), not a complete board.

The outline of a zone counts as connected copper. A slot in the board, or a zone of a different net, can cut the real zone. A pad that KiCad does not connect to zones (`zone_connect 0`, for the pad or its footprint) is not connected by one here either. Freerouting does not know this rule, so such a connection can stay open. The result field `by_zones` is the number of connections that only a zone makes. Do not call a board complete until KiCad confirms them.

After `CP_ROUTER_COMPLETE` or `CP_ROUTER_PARTIAL`, the tracks and vias with `added = true` replace **all** unlocked tracks and vias of the job. Remove those from the board first. `kept_tracks` and `kept_vias` of `CpDsnBoard` have one value for each track and via of the index: `true` means that it stays, `false` means that you must remove it. Do not use the word `locked` in the board file for this, because other copper stays too, such as arcs. The check looked at the board without them, so old unlocked copper together with the new tracks can cause a short circuit. An unlocked track that the router kept also has `added = true`.

After `CP_ROUTER_NOTHING` there is no session. Change nothing on the board, and remove no track or via. The same applies after `CP_ROUTER_FAILED`.

This check does not measure the other clearances. KiCad must check the board after the zones are filled again.

The count and the check each have a limit for their work. A board that needs more is refused with `limit_exceeded` before the router starts. For this, Copperline checks the board without a change as if it was a session, and adds the work for the new copper of a usual route: 8 tracks and vias for each missing connection. The largest number that we measured is 7. A session that needs still more is refused with `session_limit`, and it has no result. [Time of the check](#time-of-the-check) has the measured times.

## The router process

`cp_freerouting_route` writes the files in the new directory `copperline-route.stage`, runs the router there, reads its files and removes the directory. Copperline changes nothing else.

The router has a private directory for its temporary files in `copperline-route.stage`. It puts a copy of the design file there, and Copperline removes it with the other files, also when it stops the router. Only a router that runs with Java can leave a small file of Java in `hsperfdata_<user>` of the computer.

### Time limit and stop

The time limit can be from 100 milliseconds to 30 minutes.

The caller can stop the route at each moment with `cp_platform_set_interrupt`. Copperline then stops the router and its child processes, removes the directory and gives the reason `router_stopped`. There is no result then, also when the router was ready. Copperline does not look at the stop request while it counts the connections or compares a session, so it can answer some seconds later on a very large board.

When a signal ends Copperline on Linux or macOS, for example Ctrl+C, it first stops the router and removes the directory. On Windows, the system ends the router with Copperline, and the directory can stay. The next route then gives `staging_exists`.

No program can react to `SIGKILL` on Linux and macOS. When it ends Copperline, for example when the computer has no more memory, the directory stays there too. The router then continues until its own time limit. Stop it and remove the directory before the next route.

### Results

| Outcome | Meaning |
| --- | --- |
| `CP_ROUTER_NOTHING` | No connection of the examined nets is missing, except possibly those in `by_zones`. The router did not run |
| `CP_ROUTER_COMPLETE` | The session is accepted and has all connections of the examined nets, except possibly those in `by_zones`. With `distances_open`, KiCad must check the distances |
| `CP_ROUTER_PARTIAL` | The session is accepted. Some connections are missing, some copper over the edge was not used, or `near_vias` or `near_rings` is not 0 |
| `CP_ROUTER_FAILED` | No safe result. The error has the reason |

A failure has one of these reasons: `router_missing`, `router_environment`, `router_start`, `router_error`, `router_crashed`, `router_timeout`, `router_stopped`, `router_output`, `router_no_result`, `router_result`, `router_result_unreadable`, `router_version`, or a session reason. After the time limit Copperline stops the router and its child processes. A child process that leaves the process group of the router can continue on Linux and macOS. Freerouting starts no such process.

Freerouting 2.6.0 can stop with an error on a valid board (`router_error`). We saw this on one random board, where an unlocked track starts in the middle of a diagonal locked track and inside a via.

Copperline limits the memory of a child process to 4,095 MiB. On Linux this is the address space, and the router reserves more than that with its usual settings. So Copperline gives it smaller limits, with at most 2,048 MiB for the board:

- The native programs get them as arguments (`-XX:ReservedAddressSpaceSize=3g -Xmx2048m`). They do not read `JAVA_TOOL_OPTIONS`. Without these arguments, the native Linux program cannot start.
- A program that starts Java gets them in `JAVA_TOOL_OPTIONS`. It ignores the arguments.
- `MALLOC_ARENA_MAX` is set when it is not set.

The variables are removed after the run. A board that needs more memory gives `router_error`.

The router gets three quarters of the time as its own limit. Then it can save a part of the result. On a large board it can need more than the remaining quarter, and the outcome is `router_timeout`.

The report gives the time of the router process and the time of Copperline separately.

### Offline

Freerouting 2.6.0 has no offline setting. The setting `offline_mode` in its current documentation is newer. Copperline does this:

- `disable_analytics` stops the usage data. It is in the settings file and on the command line.
- Freerouting always asks a server for a newer version. No setting stops that. The proxy address `127.0.0.1:9` points to this computer and a port without a service, so the request fails here. It is in the settings file and on the command line.
- Environment variables have priority over the settings file, and arguments have priority over both. Freerouting accepts more spellings of its variable names than Copperline can examine. So the proxy, its exceptions and the place of the result file are arguments (`--network.proxy_url`, `--network.no_proxy` and `--router.result_json`), and no spelling changes them.
- For the usual names, a clear error is better. Copperline refuses to start the router when one of these is set: `JAVA_TOOL_OPTIONS`, `JDK_JAVA_OPTIONS`, `_JAVA_OPTIONS`, or the usual `FREEROUTING__` names for the proxy, the log file, the result file and the two servers.

Other settings can still change with an unusual spelling, for example the place of a log file. Do not set variables that start with `FREEROUTING__`.

On 2026-12-27 we tested this with the native Linux program in a network without other computers, with a proxy and a name server of our own. Without the arguments, 5 of 7 spellings of the proxy variable reached our proxy, and 5 variables with an empty or different value caused a search for the name of a server. With the command line of Copperline, 20 runs with these and other variables had no connection to our proxy and no search for a name. No server was started.

Without such variables, a trace of the system calls on Linux showed connections to `127.0.0.1:9` only (Java build). On 2026-12-26 we recorded the connections of the native Linux program in the test with `real`: also only `127.0.0.1:9`, and no name of a server was looked up. The same program without the settings of Copperline connected to two servers.

### Version

Copperline refuses a result from a different version (`router_version`). It does not check the hash of the program file. The native programs of the release need no Java. The jar needs Java 25.

These are the SHA-256 values on the [release page](https://github.com/freerouting/freerouting/releases/tag/v2.6.0), read on 2026-12-23. On 2026-12-26 we downloaded the files for Linux x64 and Windows x64, and their values agree. We did not download the others.

| File | SHA-256 |
| --- | --- |
| `freerouting-cli-2.6.0-linux-x64.tar.gz` | `dafccebde17577c6752e755eaba40504a6b37df03842b57be8b1bc9d17132445` |
| `freerouting-cli-2.6.0-linux-arm64.tar.gz` | `fdbe82a36a1ae1e937819670630cfb5d05e6844850afc0144792e5d6c4ca9ab5` |
| `freerouting-cli-2.6.0-macos-arm64.tar.gz` | `3ddca95100520dcb8390e88c6b35ea0609a33e58c4c1892cc78f37f7a645ff5e` |
| `freerouting-cli-2.6.0-macos-x64.tar.gz` | `f10fc56f6a3683a1de179707713e6604da7422ab0b9d16ba53b10a4d7c763ee5` |
| `freerouting-cli-2.6.0-windows-x64.zip` | `2a93b1521468a2c8f27dadd2ac891b831448968e1ab8d5d3cf390d73b7fec263` |

## Test with the real router

The normal tests use a stub program, so they need no router. To test with Freerouting, use the absolute path of its command line program and an empty directory:

```sh
copperline-router-tests /opt/freerouting/freerouting-cli fixtures/router /tmp/router-work real
```

On 2026-12-26 this test passed with the native programs of the official release on Linux x64 and Windows x64. The programs for macOS and for Linux on ARM were never run.

On 2026-12-23 we ran the Java build of 2.6.0 from Maven Central on Linux. These are its results:

| Board | Limit | Result | Router | Copperline |
| --- | --- | --- | --- | --- |
| Test board, 8 pads | 60 s | Complete, 3 connections | 3.5 s | 4 ms |
| 72 pads, 4 layers, random nets | 60 s | Complete, 48 connections | 49 s | 4 ms |
| 1,152 pads, 4 layers, random nets | 60 s | Partial, 238 of 799 connections | 49 s | 32 ms |
| The same board, 1,949 locked tracks and 798 locked vias | 60 s | Partial, 73 of 593 connections | 50 s | 271 ms |
| 1,152 pads | 8 s | `router_timeout` | 8 s | 8 ms |

We also routed 54 variants of the test board, for example with locked arcs, T-junctions, two locked tracks to one pad, old narrow tracks, blind vias, layers without routing and an origin 950 mm away. Two of these jobs have an error and were refused before the start, as intended. All 52 sessions were accepted.
We also routed 24 boards with random locked tracks. All sessions were accepted: 23 complete, and one partial with one missing connection. A separate calculation gave the same number of missing connections. The limit was 30 s. On a busier computer, two of these boards reached it (`router_timeout`).
We also routed 67 boards with random pad shapes, ovals at each angle, keepouts, holes, zones, power layers and origins, with a limit of 60 s. All sessions were accepted: 63 complete and 4 partial. The test with `real` also routes a board of 40 fine-pitch pads with two net classes, once with normal tracks and once with tracks that are too wide for its pads. One pad is alone in an area without tracks. With the default settings of Freerouting, or with an area without a name, Copperline refused these sessions.
On 2026-12-27 we routed 600 random boards with 4 layers with the native Linux program, to test [copper that comes back](#copper-that-comes-back). Most pads and some vias had `remove_unused_layers`, and tracks of other nets, with and without a lock, went over their unused copper. 300 of the boards also had pads that overlap and copper without a net. KiCad filled the zones and checked each board before and after:

- 190 results were complete. KiCad found no new error on them.
- 261 results were partial. KiCad found new errors on 73 of them, and each of these had `near_vias` or `near_rings`. On 10 boards one of these was not 0 and KiCad found no new error.
- 121 sessions were refused with `session_short`. A changed program without this refusal routed these boards again. On 2 of them the router gave a different session without a contact. KiCad reported `shorting_items` on 118 of the others. On the last one, an arc overlaps a square pad, and KiCad reports a clearance error, because it does not see each contact of an arc.
- 28 boards were refused with `board_short`. KiCad found an error on each of them before the route.

Later changes of the design file were tested again with 24 of the 67 boards, 12 special boards and the test with `real`.

The times of Copperline in the table are from a build with sanitizers. The boards have random nets, which are harder than a real board. Do not use these numbers as a benchmark.

### Time of the check

The time limit of the router does not include the time to count connections and to check the session. These are the times on 2026-12-27 (GCC, `-O2`, on a computer with other work):

| Board | Check of the session | Part of the work limit | Check before the start |
| --- | --- | --- | --- |
| 20,000 locked tracks of one net on one layer | 2 s | 76 % | 2 s |
| One track of the session for 20,000 short locked tracks in line, in a mixed order | 1 s | 18 % | 2 s |
| 5,000 pads of one net, each with a short track beside its centre | 1 s | 29 % | 0.1 s |
| `vme-wren` with its 24,849 tracks | Less than 2 s | 37 % | Accepted, 95 % of the limit |
| `jetson-agx-thor-baseboard` with its 18,144 tracks | Less than 2 s | 17 % | Accepted, 24 % of the limit |
| 8 pads with a curve, that can lose their copper, at 2.54 mm | | | Less than 0.1 s, 0.4 % of the limit |
| 80 such pads with a circle | | | 3 s, 42 % |
| 290 such pads with an arc | | | 2 s, 29 % |
| 80,000 overlapping locked tracks | | | Refused after 10 s |
| 20,000 overlapping locked tracks, all in the session | Refused after 7 s | | Refused after 7 s |

Overlapping means that each track crosses many others or is over them. A usual board does not have this.

Each line of a circle, an arc or a curve in a custom pad is one piece of copper, and a circle has 127 of them. The work for two such pads that are near each other grows with the product of their pieces. A board with 160 such pads with a circle in rows of 29 is refused with `limit_exceeded` after 4 s.

### KiCad demonstration boards

On 2026-12-23 we made jobs from 19 demonstration boards of KiCad 10.0.9. Two of them have no net for the router. We compared the copper of each pad, the holes, the outline and the drawn copper with KiCad. The largest difference is 0.01 mm, on custom pads with curves. In the boards with all tracks, the number of missing connections is that of KiCad. The largest boards have 4,800 and 6,900 pads and need 0.6 s and 0.4 s for the job.

On 2026-12-26 we removed all tracks and vias from 13 of these boards, and routed them with the native Linux program. KiCad filled the zones and checked each board before and after. Five routers ran at the same time on one computer.

| Board | Connections | Missing, 60 s | Missing in KiCad, 60 s | Missing, 10 min | Missing in KiCad, 10 min | New errors in KiCad, 60 s and 10 min |
| --- | --- | --- | --- | --- | --- | --- |
| `ecc83-pp_v2` | 14 | 0 | 0 | - | - | None |
| `ecc83-pp` | 14 | 0 | 0 | - | - | None |
| `sonde_xilinx` | 48 | 0 | 0 | - | - | None |
| `pic_programmer` | 86 | 3 | 4 | 3 | 4 | None |
| `complex_hierarchy` | 87 | 3 | 5 | 3 | 5 | Thermal 2 and 2 |
| `RoyalBlue54L-Feather` | 128 | 79 | 95 | 50 | 64 | Hole to hole 1 and 0 |
| `StickHub` | 128 | 11 | 14 | 5 | 7 | Mask 16 and 21, Thermal 0 and 1 |
| `interf_u` | 161 | 0 | 4 | - | - | Thermal 6 |
| `multichannel_mixer` | 173 | 0 | 2 | - | - | None |
| `CM5_MINIMA_3` | 208 | 93 | 112 | 5 | 18 | None |
| `One-Air-Max` | 269 | 19 | 51 | 5 | 50 | Mask 5 and 6 |
| `tinytapeout-demo` | 300 | 190 | 194 | 85 | 87 | None |
| `kit-dev-coldfire-xilinx_5213` | 478 | 261 | 259 | 79 | 85 | Hole to hole 0 and 1 |

All sessions were accepted. No new track or via had a clearance, short circuit, edge or hole clearance error. Five boards are complete after 60 s, and we did not route them again with 10 minutes. "Hole to hole" is two new vias of one net that are too close. "Thermal" is `starved_thermal`, a zone with too few connections to a pad. "Mask" is `solder_mask_bridge` at an opening that is not part of a pad.

Each number is for the nets that the router gets. "Missing" does not include connections that only a zone makes. KiCad fills the zones around the new tracks, and then a zone can be in more than one part. This is the usual difference between the two numbers.

60 s is too short for most boards with more than 100 connections. More time helps, but none of the eight other boards became complete in 10 minutes. `pic_programmer` and `complex_hierarchy` stopped before the limit with 3 missing connections.

On `One-Air-Max` the router drew 3 tracks in zones on power layers. They are not used. On `CM5_MINIMA_3` and `tinytapeout-demo` it drew 7 and 16 items over the edge in 60 s, and 9 and 27 in 10 minutes. They are not used either.

The router stops at its time limit, so these numbers change between two runs and with the load of the computer.

We also routed the 13 boards with their own tracks as the start. The router can change the unlocked ones. On `RoyalBlue54L-Feather` all 183 vias stay, because their type is blind but they go through the complete board.

| Limit | Result | Boards |
| --- | --- | --- |
| 60 s | Complete, and KiCad has 0 missing connections | `ecc83-pp`, `ecc83-pp_v2`, `sonde_xilinx`, `StickHub`, `multichannel_mixer` |
| 60 s | Complete without the connections that a zone makes. KiCad has 1, 4 and 9 missing | `complex_hierarchy`, `interf_u`, `One-Air-Max` |
| 60 s | Partial: 1 and 3 missing, in KiCad 1 and 5 | `pic_programmer`, `RoyalBlue54L-Feather` |
| 60 s | `router_timeout` | `CM5_MINIMA_3`, `kit-dev-coldfire-xilinx_5213` |
| 10 min | Complete, and KiCad has 0 missing connections | `CM5_MINIMA_3`, `kit-dev-coldfire-xilinx_5213` |
| 10 min | Partial: 1 missing, in KiCad 1 | `pic_programmer` |
| Each | `board_short` before the router starts. An earlier version routed it in 10 minutes with 8 missing connections | `tinytapeout-demo` |

`kit-dev-coldfire-xilinx_5213` needs about 60 s: an earlier run was complete after 58 s. On `CM5_MINIMA_3` two new vias of one net are too close.

The clearance errors and short circuits that KiCad reports are where the demonstration board already has them, with one exception on two boards. On `StickHub`, a track and a via have a space of 149.51 µm, and the rule is 150 µm. KiCad permits 0.5 µm less than the rule. The router has a grid of 0.1 µm, so the rounded space is 149.46 µm, and KiCad reports it. `tinytapeout-demo` has the same with a via and a pad: 229.5 µm, and the rule is 230 µm. Thus an unlocked track or via that the router did not move can get such an error.

## What is not here

| Missing | Waits for |
| --- | --- |
| Apply the accepted tracks to a board | Board edits, T10 (#62) |
| Check the other clearances after routing | KiCad proof, T3 (#55), and copper geometry, T6 (#58) |
| A command and the report for a user | The parts above |
