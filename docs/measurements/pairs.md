# Differential pairs

A pair has two lines. With two nets, each net is a line. With parts in series, the nets with rank 1 are one line and the nets with rank 2 the other one. With one net, or without the ranks, a check is incomplete without a value.

"Beside each other" means: two traces on the same layer with an angle of at most 1 degree, where a line at a right angle from the one meets the other one, and no other trace of the pair is between them. A third trace is between them where its middle line is outside of the copper of both. Two arcs count if the middles of their circles are nearer to each other than the width of a trace. For the gap, an arc of less than 1 degree counts as a straight trace. An arc of the one line beside straight tracks of the other line has no gap of this kind: see "Parts that are not parallel". If a line has two tracks beside each other or on each other, each of them has its gap to the other line. A track does not hide another one if its middle line is on the copper of that track. Parts that follow each other at the same distance are one parallel part, also around a curve of short tracks. A parallel part that is shorter than the distance of its middle lines does not count, because this is only the effect of a bend. A parallel part from two pads or from two vias up to its first bend does not count if the same two nets have another part. So with parts in series, each section between two such parts has its own gap. Two nets are a section if one of them has its longest parallel part beside the other one.

**Parts that are not parallel.** A part of a line can be near the other line without a parallel part beside it. Examples are two arcs with different middles, an arc beside straight tracks, and two tracks with an angle. For the gap and for the differential impedance, the engine measures the real distance there, at points that are 1/20 of the usual distance of the two middle lines apart, and at 1 µm or more. A part is near if this distance is up to 2.5 times the usual one.

- If the real gap differs from that of the parallel parts by not more than 2 %, the difference and the space between two points are in the error of the gap.
- If it differs by more, the check is incomplete, and the note gives the place, the length and the gap.
- A short part is only the effect of a bend, or the place where the lines go to their pads. It has no effect up to 2.5 times the usual distance between two parallel parts, and up to 8 times where the lines go away from each other.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Width (`pair.width`) | The smallest and the largest width of all tracks of both lines. As in KiCad, a track that is completely in a wider one also counts. For the other rules, a straight track in a wider one does not count. | 0 | A net is not completely routed, or a line has a zone or a shape with no width. A wrong width of a track still gives a violation |
| Gap (`pair.gap`) | The smallest and the largest gap from copper to copper at both ends of each parallel part. | 1 nm, and some nm at an arc. At two quarter circles with middles that are 0.1 mm apart, it is 0.034 mm. Up to 2 % of the gap more with parts that are not parallel. | The same, or a line has a zone or a shape: it is not compared. Also if a part that is not parallel has another gap. Without a parallel part there is no value. |
| Length without the other line (`pair.uncoupled_length`) | For each line, the length of its middle lines without the other line beside them. The value is the larger one of the two lines. A part that the gap does not count is included. As in KiCad, a part is also included if the middle lines of its two straight tracks meet within 2.1 m of the origin of the board. For a gap of 0.3 mm, this is an angle of more than 0.01 degrees. For two arcs, the length beside each other is that of KiCad: at a bend, the outer arc is longer, and the difference has no other line beside it. | 1 nm for each track, because KiCad rounds the length of each one. 0.002 % of the length of an arc of less than 1 degree. | A net is not completely routed, or a line has a zone or a shape |
| Vias without a partner (`pair.unpaired_vias`) | For each two layers, the difference between the number of vias of both lines that connect them. The value is the largest difference. A pin with a plated hole counts as a via if traces on two layers end in it. | 0 | A net is not completely routed |
| Spacing (`pair.spacing`) | The smallest distance from the pair to another signal on the same layer, without the fan-out of shared parts. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | A net is not completely routed. None found without another signal. |

**Fix**

- Width: if up to eight tracks are outside of the limit, they get the width of the longest track inside of the limit. A wider track must keep 0.2 mm to all other copper, also to the other tracks of the fix. A narrower track must keep its connections: there is no fix if other copper of the net only touches the part that goes away. A locked track, nine or more tracks outside, or a pair with all tracks outside have no fix.
- The other rules have no fix. They need another way for the traces.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Width | Both lines are completely routed, and all of their copper is tracks, arcs, vias and pads. |
| Gap | The same, and each part of a line that is near the other line has a measured gap. Short parts at bends and pads are the only exception: see "Parts that are not parallel". |
| Length without the other line, vias without a partner | The same as for the width |
| Spacing | Both lines are completely routed. Copper of other nets without a known shape is farther away than the result. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. For the vias without a partner, only a counterbore has an effect, because it can divide the net. Other copper is no via. An exception is `pair.spacing`: it only looks at the copper that is not farther away than the result, and at a counterbore that can remove the nearest copper.

**Known limits**

- Spacing: copper of which the shape is not known, such as a zone without a fill, makes the check incomplete. It has no effect if it is farther away than the nearest known copper.
- Width: a pair with a gap of less than 0.2 mm gets no fix, because the check of free space does not know the smaller clearance in a pair.
- Zones and shapes of the two lines have no middle line, so the width, the gap and the length without the other line do not include them, and the answer is then incomplete. A teardrop does not count as a zone.
- Length without the other line: if the arc of the net `_N` starts some nanometres before the arc of the net `_P`, KiCad counts no part of the two arcs, and so does Copperline. The two names must be the same except for `P` and `N`, or `+` and `-`, and only digits and `_` can follow, for example `CK_P_1` and `CK_N_1`. For other names, KiCad has no pair, and the shorter one of the two possible lengths counts.
- Length without the other line: it counts tracks, and not the height of the vias. A trace that is near the pad is not shortened as in the routed length.
- Spacing: without a ground net in the obligation, supply nets count as signals.
- Spacing: the value for a limit that is a number of times the distance to the plane needs a stackup in the board file and a plane on another layer. For a pair on two layers it is the larger distance.
- Spacing is slow for a long pair on a large board: 0.34 s for 240 mm on a board with 1,500 parts. The other rules need 0.1 to 15 ms there.
- A pair with more than 4,096 tracks is not measured, and the note says so.

**Known differences to KiCad 10.0.9**

The definition above, or a limit of KiCad, permits these differences to `diff_pair_gap` and `diff_pair_uncoupled`. The name is the one in the results of the [paired runs](../layout-measurements.md#kicad-decides). The runs check the cause of each difference that has a name.

| Rule | Name | Difference | Stricter |
| --- | --- | --- | --- |
| Gap | | KiCad accepts a gap that is up to 0.5 µm smaller or larger than the limit, and sometimes a little more between two arcs of less than 1 degree. | Copperline |
| Both | `from-pads` | Copperline does not count the straight parts from two pads or two vias if the same two nets have another part. KiCad does. | Gap: KiCad. Length: Copperline |
| Both | `corner` | KiCad does not count a part if another track of the pair is on the shortest line to the other part. Copperline measures at a right angle. | Gap: Copperline. Length: KiCad |
| Gap | `not-parallel` | KiCad has no gap where the middle lines of two straight tracks meet within 2.1 m of the origin of the board. Copperline measures the gap for an angle of up to 1 degree. For two tracks that KiCad takes as parallel, it reads only the smallest gap. | Copperline |
| Both | | Copperline does not count parts at a bend that are shorter than their distance. KiCad does. | Gap: KiCad. Length: Copperline |
| Both | | Copperline also counts two traces with copper of another net between them. KiCad does not. | Gap: Copperline. Length: KiCad |
| Length | | If a line has tracks on both sides of the other one, or an arc two times, KiCad counts the length beside each other two times. This can hide a part that is alone. Example: 10 of 30 mm have the other line on both sides. Copperline gives 20 mm, KiCad 10 mm. | Copperline |
| Length | | With parts in series, KiCad has a value for each two nets. Copperline has one for the two lines. | Copperline |
