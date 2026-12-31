# Traces that measure a current

The subject is the sense resistor, or its two pads. The pins that measure have the role "serves". For each pin, the check follows the net from the pin to the resistor. The line can go through resistors in series: parts with the reference R and two pads that are fitted. No way goes through a resistor that is not fitted. Then it follows the copper of each net from pad to pad.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Lines that do not start on the pad (`sense.off_pad_starts`) | Counts the pins with a line that also touches other copper. The check follows all copper of the line on the net of the resistor, without the copper of its pad. If it comes to a pad of another part, the line shares copper with the load, or with another part. | 0 | The copper does not connect the pin to the resistor, or the pin has no way to the resistor in the netlist |
| Length without the other line (`sense.unpaired_length`) | The shortest way of each line along its traces. The value is the largest length without the other line beside it with a gap of at most 3 times the width of the wider line. | 1 µm for each net, and 2 times each step from the middle of one trace or via to the next one | A line has no way along traces |
| Objects between the lines (`sense.parts_between`) | Counts the pads, vias, traces and filled areas of other nets in the area between the two lines, on a layer that both lines use there. | 0 | A line has no way along traces, or the two lines have no layer in common |

No rule has a fix, because another way for a line is a decision of the engineer.

**What counts**

- A line through a filled area has no clear way. So the last two rules are incomplete for it, and the note says so. The first rule follows filled areas too.
- A test point or a capacitor on a line counts as another part. Give it the role "serves" if it belongs to the line.
- A resistor in series on a line is a part of it if it leads to a pin with the role "serves". The way does not go through the other net of the sense resistor, and not through a net with more than 16 pads.
- If two resistors, or two chains of them, connect the same two nets of a line, the line has more than one way. The board does not say which one counts, and the result must not depend on the order in the file. So the check is incomplete and has no value. The note names the resistor.
- Copper without a pad at its end does not count as a violation. But if a pad on the net of the resistor has no connection to it, the trace of the load is missing. This trace can start on the line, so a line without a violation is then `not_checked`.
- The parallel parts directly at two pads count as beside each other, other than for a pair.
- Objects between the lines: a trace counts one time for each net and layer, a filled area one time, and a pad or a via one time for all layers. A trace counts with its middle line, a round pad or via with its middle, and each other object with its outline. An object without a net does not count.
- Objects between the lines: if two pins are on one part, only such two pins are compared. The value is that of the two lines with the most objects.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| All three rules | The pins of each line are on one net, or behind a resistor in series, and there is only one way through resistors. Known copper connects each pin to the sense resistor. For the last two rules, this copper is only tracks, arcs, vias and pads. All copper of a net in the area between the lines has a known shape. A text or a drawing without a net does not count, so it has no effect. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a hatched drawing of such a net or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this.

**Known limits**

- The copper of a line that is less than half of the width of the load trace from the pad belongs to the pad: 1 mm for a load trace of 2 mm. If the load trace touches the line only there, the check does not find it.
- If a resistor goes from a line to the other end of the sense resistor, the check is incomplete. An example is a difference amplifier at the low side: one resistor goes from its input to the sense resistor, and one from the same input to ground, which is the other end. The netlist does not say which of the two is the line.
- At most 15 pins, and at most 8 nets for one line. A resistor array is not a resistor in series here.
- All checks need less than 20 ms on a board with 1,500 parts, also if the line is on the ground net.
