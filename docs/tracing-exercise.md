# Tracing exercise: motor control example

This record belongs to the [review drawings](review-drawings.md#tracing-exercise). A person answers the questions with the drawings only.

**Status: not passed. The first reader did not answer the questions, because the pages below the overview were not easy to read. The second exercise has new drawings and waits for the answers.**

## Questions

1. The guard at connector `J2` opens. Which two command signals no longer reach the motor driver?
2. Follow the speed command from pin 5 of the controller `U2` to the motor driver `U4`. Write each pin that it enters or leaves, and the page.
3. Follow the motor current signal from pin 4 of the motor driver `U4` back to the controller `U2`. Write each pin and the page.
4. Where were you not sure?

## Record

| Item | First exercise | Second exercise |
| --- | --- | --- |
| Drawings | The `motor-control` example of `fixtures/schematic/motor-control.plan.json`, 7 pages | The same example with the style `detail` for the six child sheets, 7 pages |
| Digest of the package | `fnv1a64:f1fc4d14240f4ddb` | `fnv1a64:3e80a33dd8637aff` |
| Person and date | The maintainer, 2026-12-23 | Pending |
| Time | Not recorded | Pending |
| Wrong answers | None recorded. The questions have no answer. | Pending |
| Unclear places | The motor controller page and the pages below it. Name labels alone connect the parts there. The reader asks for drawn wires that also have the label. | Pending |

**Result of the first exercise:** the pages below the overview have the default style `simple`, which connects the parts with labels. That is a fault of the drawing for this use, although no check had a finding. A reader must see the connection as a wire, and the label gives the name of the wire. The second exercise uses the style `detail` for these pages, with the wires of [issue #14](https://github.com/Gopalzz-work/copperline/issues/14). The questions stay the same for the second exercise with the new drawings.

The answers come from the netlist of KiCad, and not from this page. Do not give them to the person before the exercise.
