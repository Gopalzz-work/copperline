# Values of decoupling capacitors

The subjects are the capacitors at one supply pin, or their pads. The role "serves" has the pin. Only fitted capacitors between the net of the pin and one other net count. If the obligation names the ground net, this must be the other net. Else it is that of the first capacitor.

| Rule | How it measures | Error | Incomplete or not examined | Fix |
|---|---|---|---|---|
| Ratio of the values (`decoupling.value_ratio`) | The largest capacitance divided by the smallest one. One capacitor has the ratio 1. The note names both parts with their values. | 0, or 0.000001 if the ratio is rounded | A capacitor is not compared, and the check is incomplete, if its value is not clearly a capacitance, if it is not fitted, or if it is not in parallel. Also incomplete with more than one pin. | None: the engine cannot select a part |
| Order of the values (`decoupling.value_order`) | Each capacitor has a rank, and a smaller rank must be nearer to the pin. The value is the number of capacitors that are nearer than one with a smaller rank, or as near. The distance is that between the copper of the pads. | 0 | The same, but the value text is not read. Incomplete with only one capacitor, because an order needs two, and if all capacitors have the same rank. Also incomplete if a part has more than one rank, or if the obligation names a net and not a pin. | Exchanges the places of equal parts |

**Which texts are a capacitance.** "4u7", "100n", "100n/50V", "0.1uF" and "0.1 µF" are clear. A number without a unit letter, such as "0.1" or "104", is not, because it can be in µF or a code. A value of 0.1 F or more is not used for decoupling, so it is also not clear.

Behind the capacitance, only a voltage, a tolerance, a dielectric (such as "X7R") and a size (such as "0402", or "1608" in the metric system) can follow, with a space or a mark such as "/" or "_" between them. With any other text, for example "100n x2" or "100n//10u", the capacitance is not clear, because the text can change it.

**The fix for the order.** Two capacitors change places if they have the same footprint, side and angle, and the same pads with the same nets, and if they are not locked. The traces then stay connected. The fix has one move for each part, and at most eight. It exists only if it makes the number smaller. The prediction is the number after the moves, and it is exact.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Ratio of the values | Each capacitor is fitted, is between the net of the pin and the same other net, and has a clear capacitance: see above. |
| Order of the values | Each capacitor is fitted and in parallel, and there are at least two different ranks. Only the pads count, so other copper has no effect. |

**Known limits**

- The order uses straight distances. The length of the trace is not in it.
- Two distances that differ by not more than their error (4 nm) are equal, and an equal distance is a wrong order.
- The rule compares the drawn values. The tolerance and the loss of capacitance with the voltage are not in it.
