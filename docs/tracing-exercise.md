# Tracing exercise: motor control example

This record belongs to the [review drawings](review-drawings.md#tracing-exercise). A person answers the questions with the drawings only.

**Status: done. In the second exercise the reader followed the three paths to the correct parts. Answers 1 and 3 agree with the netlist. Answer 2 has a wrong pin and a missing pin. The reader said that the text of this answer was confusing.**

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
| Person and date | The maintainer, 2026-12-23 | The maintainer, 2026-12-23. Before answers 2 and 3, the reader asked for an explanation of the two questions. It gave the pages of `U2` and `U4` and the method, and no part of an answer. |
| Time | Not recorded | The reader did not state it. Answers 2 and 3 came about 10 minutes after the explanation. |
| Wrong answers | None recorded. The questions have no answer. | Answer 2: the reader also gave pin 5 of `U3`, which is the direction and not the speed, and did not give the pin of `U4`. Answer 3: the reader first wrote pin 4 of `U2` and corrected it to pin 3 in the next message. |
| Unclear places | The motor controller page and the pages below it. Name labels alone connect the parts there. The reader asks for drawn wires that also have the label. | The reader named none. After the result, the reader wrote "all good". |

**Result of the first exercise:** the pages below the overview have the default style `simple`, which connects the parts with labels. That is a fault of the drawing for this use, although no check had a finding. A reader must see the connection as a wire, and the label gives the name of the wire. The second exercise uses the style `detail` for these pages, with the wires of [issue #14](https://github.com/Gopalzz-work/copperline/issues/14). The questions stay the same for the second exercise with the new drawings.

**Result of the second exercise:** the answers against the netlist of KiCad are:

| Question | Netlist | Reader | Result |
| --- | --- | --- | --- |
| 1 | `PWM_SAFE` and `DIR_SAFE` | `PWM_SAFE` and `DIR_SAFE` | Correct |
| 2 | `U2.5` (page 2), `U3.1` and `U3.6` (page 4), `U4.8` (page 3) | `U2.5`, `U3.1` (page 4), `U3.5` and `U3.6`, `U4` | The parts are correct. `U3.5` is not on this path, and the pin of `U4` is absent. |
| 3 | `U4.4` (page 3), `U5.3` and `U5.1` (page 7), `U2.3` (page 2) | `U4.4`, `U5.3` (page 7), `U5.1`, `U2.3` | Correct. The reader first wrote `U2.4` and corrected it to pin 3 in the next message. |

The reader gave the page of `U3` and the page of `U5`. The pages of `U2` and `U4` are absent from answers 2 and 3. That is not counted as a fault, because the explanation before the answers gave these two pages. The reader also did not give the resistor pins `R6.1` on the first net and `R4.1` on the second net of question 3. That is not counted, because the question asks for the path between the two parts.

After the result, the reader wrote "all good. for question 2 my answer just confusing". Thus the reader gives the text of the answer as the reason for the wrong pin, and not the drawing. The exercise does not show which output of `U3` the reader connected to the speed. The human review can look at this place. The inputs and the outputs of `U3` are at two sides of one block, and only the names `IN1` and `OUT1` show which output belongs to which input.

The answers come from the netlist of KiCad, and not from this page. For a new exercise, use another design, because this page now has the answers.
