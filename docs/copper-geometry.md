# Copper geometry

Copperline measures the copper that is really on a board: distances, areas, the length of a path and its narrowest place. The board file has only pads, tracks and filled polygons. The geometry joins them first, so a track into a zone, or two zones that overlap, count as one area.

No command uses it yet. The checks of [layout obligations](specs/2026-12-22-phase-2-pcb.md) will use it, and also the placement and the router.

| Question | Function |
| --- | --- |
| How far apart are two shapes? | `cp_geom_distance` |
| How deep is a via in a pad? | `cp_geom_depth` |
| How far is a shape from the copper of a net, or from the edge of a plane? | `cp_geom_mesh_distance`, `cp_geom_edge_distance` |
| How large is the copper, and in how many pieces is it? | `CpGeomMesh`, `cp_geom_part_at`, `cp_geom_part_area` |
| Where does a track cross an opening in the plane beneath it? | `cp_geom_cover` |
| How long is the shortest way in the copper between two pads? | `cp_geom_path` |
| How wide is the narrowest place on the way between two pads? | `cp_geom_neck` |

The comments in `engine/src/geom.h` are the reference for each function, its status and its errors.

## Use it on a board

`engine/src/geom_board.h` makes the shapes from the [board index](kicad-board-format.md#the-index-in-c). One mesh has all copper of one net on one layer.

```c
cp_geom_memory_reset(&memory);
for (uint32_t i = 0U; status == CP_GEOM_OK && i < index->copper_count; ++i) {
    status = cp_geom_board_mesh(index, net, (CpBoardLayer)i, &list, &memory, &meshes[i]);
}
/* After a check of the status: */
status = cp_geom_board_links(index, net, links, capacity, &geom.link_count);
status = cp_geom_net_init(&geom);
```

- For a path, take the ports of both pads from `cp_geom_board_ports`. They are in the middle of the pads.
- For a neck, take them from `cp_geom_board_exits`. They are directly outside the edge of the pad, so a small pad does not limit the result. All shapes of a custom pad together are one pad. Each position also has the width of the contact there. Thus the result shows a track that touches the pad with only the end of its round part. A gap between straight edges of up to 50 nm is no gap, and one of more than 250 nm is always a gap. Each curved edge can make both limits wrong by 1,000 nm. So with one curved edge, only a gap of more than 1,250 nm is always a gap.
- Only `CP_GEOM_OK`, `CP_GEOM_OFF_COPPER` and `CP_GEOM_NOT_CONNECTED` are results. After any other status nothing was measured. This is never a pass.
- Before a pass, read `hatched` and `unfilled` of each mesh, and `cp_board_unmeasured`. If one of them is not 0, the measurement does not have all copper. Fill the zones in KiCad first. `unfilled` counts zones without a fill on any layer. KiCad fills all layers of a zone together, so a zone that has filled copper on another layer is complete.

## What counts as copper

- Zones count with their filled polygons, not with their outlines. Thermal reliefs and clearances are thus in the measurement.
- The holes in pads and vias are not cut out. The real copper near them is less.
- A pad or via can lose its unused copper on a layer. It has copper there only with a connection. The rule is the same as in KiCad 10.0.9, and [Removed copper](board-pictures.md#removed-copper) describes it.
- Areas of copper that touch at only one point are not connected there.
- Graphic shapes on copper count when they have the net. Texts do not have an outline in the index.

## The width of a neck

The width is the diameter of the largest circle that can move in the copper from one end to the other. In a straight track this is the width of the track. In a zone it is the shortest line between two edges that the way cannot avoid.

- The circle must cover the position where it starts and the position where it ends. It must also cover each via that it uses.
- A way that starts at the edge of a pad is not wider than the contact with the other copper there.
- A via limits the way by the circumference of its hole.
- Ways next to each other do not add up. Four spokes of 0.5 mm give 0.5 mm.
- The thickness of the copper has no effect.

Three simpler rules were tried first, and tests refused them. The sides of the triangles alone gave the diagonal of a track, not its width. The distance from the middle line to the edge missed a track that goes into a plane beside its end. A circle that only covers the first position could be on the wrong side of a narrow place.

## How it works

1. Each shape goes into a mesh of triangles that has all outlines as lines. Where outlines cross, they get a new corner. Exact integers decide on which side a point is.
2. Each triangle counts how often the outlines go around it. This gives copper, holes and pieces.
3. A second mesh has only the edges of the copper. It gets a corner on an edge opposite to each narrow place, so each neck is a side of a triangle.
4. A path search goes through the sides of the triangles. It gives the exact shortest path in this mesh, not a path on a grid.
5. A neck search goes through the same sides, the widest way first.

The caller owns all memory. No function allocates, and none calls itself.

## Errors

The comment at the start of `geom.h` has all errors. The most important ones are:

- Lines take the place of curves, with an error of 1 um. A distance between two shapes uses exact curves.
- A corner of a mesh is a whole nanometre. An edge can move by up to 50 nm.
- The end of a contact at a pad has the errors of both edges and 150 nm more. Where the other copper goes away from the pad at a small angle, this error is many times larger. The comment of `cp_geom_board_exits` in `geom_board.h` has the formula.
- Where two curves cross, a small error of the curves moves the corner far. The comment has a formula.
- When a value is nearer to its limit than its error, the measurement does not decide.

KiCad stays the judge of clearances. These measurements are for questions that KiCad has no rule for.

## Speed

The times are from a cloud machine with an Intel Xeon processor at 2.30 GHz and four cores. All nets on all layers were built one after the other on one core.

| Board | Net layers | All meshes | Slowest mesh | Slowest path | Slowest neck |
| --- | --- | --- | --- | --- | --- |
| Panel with 500 parts, 2,000 pads and 500 nets | 2,000 | 0.5 s | 6 ms | below 0.1 ms | 0.2 ms |
| KiCad demonstration board `video` | 2,352 | 1.7 s | 0.37 s | 0.19 s | 19 ms |
| KiCad demonstration board with 1,125 parts | 13,870 | 6.8 s | 0.6 s | not measured | not measured |

A change needs new meshes only for the nets and layers that it touches. On the panel this is far below the target of 50 ms. A ground zone with 20,000 to 70,000 corners needs 80 to 300 ms for each layer, so a move of a part on such a net is slower than the target.

## Evidence

- **Second calculation**: the tests compare random copper with a simple calculation on samples and on a grid. They also have cases with values that a person can calculate.
- **KiCad 10.0.9**: on 19 demonstration boards, pieces, holes and areas of all 43,320 net layers agree with the filled copper of KiCad. The largest mean distance between the edges was 0.41 um. On 17 boards, the connections of 4,974 of 4,975 pad pairs agree. In the other pair, one pad is on a separate island of a zone. The KiCad interface gives only the zone and not the island.
- **Contacts at a pad**: 1,600 random pads of two to four shapes have the same neck as the same pad with one outline. The width of a contact differs by less than 5 um, and by up to 14 um where the other copper goes away from the pad at a small angle. Another 8,800 pads with random copper have the same contacts as in a calculation with Shapely.
- **Removed copper**: 41,878 pads and vias at random positions have copper on the same layers as in KiCad. They have all kinds of holes, back drills and settings for unused copper. Another 9,437 with many slots that are longer than their copper also agree. With drills from both sides, 8,156 of 8,165 agree. In the other nine, the drill from the top is larger than the drill from the bottom, and Copperline can find less copper than KiCad: the board index keeps only the larger size. Another 24,000 turned pads with round or cut corners beside a large back drill also agree, except 13. These have round and cut corners together, and KiCad uses lines in the place of the arcs. Another 14,000 pads with cut corners agree, except 3 for the same reason. They have all forms that a file can have: KiCad reads each of them as a rectangle with round and cut corners. In 173,000 pads and vias with all these settings together, 12 others differ, and the reason is not known.
- **Deliberate faults**: about 90 changes were put into the code, one at a time. The tests find all except eight. Two of these change only the time, one the direction of a search, two a tolerance below 12 nm, and three remove a protection that no input could reach or that only a sanitizer sees.

The comparisons with KiCad and with the Python library Shapely ran by hand. They are not in the repository.

[Regression properties](agents/regression-properties/geom.md) has the corrected defects.
