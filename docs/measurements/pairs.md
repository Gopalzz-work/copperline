# Differential pairs

A pair has two lines. With two nets, each net is a line. With parts in series, the nets with rank 1 are one line and the nets with rank 2 the other one. With one net, or without the ranks, a check is incomplete without a value.

"Beside each other" means: two traces on the same layer with an angle of at most 1 degree, where a line at a right angle from the one meets the other one, and no other trace of the pair is between them. Two arcs count if they have almost the same middle. Parts that follow each other at the same distance are one parallel part, also around a curve of short tracks. A parallel part that is shorter than the distance of its middle lines does not count, because this is only the effect of a bend. A parallel part from two pads or from two vias up to its first bend does not count if there are other parts.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Width (`pair.width`) | The smallest and the largest width of all tracks of both lines. | 0 | A net is not completely routed: a wrong width still gives a violation |
| Gap (`pair.gap`) | The smallest and the largest gap from copper to copper at both ends of each parallel part. | 1 nm, and some nm at an arc | The same. Without a parallel part there is no value. |
| Length without the other line (`pair.uncoupled_length`) | For each line, the length of its middle lines without the other line beside them. The value is the larger one of the two lines. A part that the gap does not count is included. | 1 nm. 0.002 % of the length of an arc of less than 1 degree. | A net is not completely routed |
| Vias without a partner (`pair.unpaired_vias`) | For each two layers, the difference between the number of vias of both lines that connect them. The value is the largest difference. A pin with a plated hole counts as a via if traces on two layers end in it. | 0 | A net is not completely routed |
| Spacing (`pair.spacing`) | The smallest distance from the pair to another signal on the same layer, without the fan-out of shared parts. | 2 nm, or 1 µm at a curve | A net is not completely routed. None found without another signal. |

**Fix**

- Width: if one or two tracks are outside of the limit, they get the width of the longest track inside of the limit. The wider track must keep 0.2 mm to all other copper, also to the other track of the fix. A locked track, three or more tracks outside, or a pair with all tracks outside have no fix.
- The other rules have no fix. They need another way for the traces.

**Known limits**

- Width: a pair with a gap of less than 0.2 mm gets no fix, because the check of free space does not know the smaller clearance in a pair.
- Length without the other line: it counts tracks, and not the height of the vias. A trace that is near the pad is not shortened as in the routed length.
- Spacing: without a ground net in the obligation, supply nets count as signals.
- Spacing: the value for a limit that is a number of times the distance to the plane needs a stackup in the board file and a plane on another layer. For a pair on two layers it is the larger distance.
- Spacing is slow for a long pair on a large board: 0.34 s for 240 mm on a board with 1,500 parts. The other rules need 0.1 to 15 ms there.
- A pair with more than 4,096 tracks is not measured, and the note says so.
