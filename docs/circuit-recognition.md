# Recognition of circuits

Copperline finds common circuits on a KiCad board and proposes their layout obligations. It needs only the board file. A schematic, a Phase 1 manifest or a stated limit is not necessary.

`engine/src/recognise.h` is the interface: `cp_recognise` reads a [board index](kicad-board-format.md#the-index-in-c) and adds obligations to a set. No command uses it yet. The checks of the board and the decisions about each obligation are in [issue #56](https://github.com/Gopalzz-work/copperline/issues/56).

## What it finds

| Kind | Necessary evidence | Obligations |
| --- | --- | --- |
| `converter` | An inductor from a switch node to an output with a capacitor to ground. The switch node has a pin with the name of a switch pin, or transistors and diodes to a supply and ground. A pin with the name of an output or of a transistor, such as `OUT`, `S` or `SwE`, also counts if a diode shows that it switches and the IC controls the voltage: it measures the voltage behind the inductor, or it has a pin such as `COMP`, `RT` or `BST`. If not, the match is only possible, because a switch for a load, an amplifier or a linear regulator can also have an output with a diode and an inductor. A diode with the name of a protection part or a Zener diode does not show that a pin switches. A transistor from the supply with a diode to ground is a converter if an IC with the pins of a converter drives it, and else only a possible one. It is also only possible if the IC measures the voltage before the inductor, has its input and its output at the two ends of the transistor, or has no return pin at the source of the transistor on the switch net. A pin without a name gives only a possible match. A transistor with only resistors, capacitors or diodes at its gate does not switch, and a diode across the inductor shows the coil of a relay or a valve. A pin `L1` counts only if it gives power or if the IC has another pin of a converter, because a radio can have such a pin for a coil. A half bridge without an inductor also counts, for example for a motor. If its rail does not have the name of a supply, the names must show the drain of the high transistor at the rail and its source at the switch net. | Length and layers of the loop with the switched current, area of the switch node, distance of the feedback net, copper width, current density and vias of the power path |
| `gate_driver` | An output with the pin name of a gate drive that goes to the gate of a transistor, directly or through a resistor. An output such as `OUT` counts if the IC has a logic input and no amplifier input, or the pins of a controller, such as `RT/CT`. A transistor between a supply and a net with a capacitor to ground is a load switch and not a match. This is also so if the driver measures the voltage of this net or has no return pin there, as a hot-swap controller | Length and layers of the gate loop, copper width and current density of the gate net |
| `sense_resistor` | At most 1 ohm, and an amplifier or controller that measures at both ends, or at one end if the other end is ground. A resistor can have its own pins or small pads for the sense lines | Start of the sense lines at the pads, side-by-side sense lines, parts between them, copper width, current density and vias of the measured path |
| `thermal_pad` | A pad with at least four times the area of each other pad, between them or named in the footprint. For a footprint with a tab, such as SOT-223: two times the area | Vias in the pad, contact with a plane, copper area. A pad on the switch net of a converter has only the copper area, because this net must be small |
| `crystal` | The name or value of a crystal or oscillator, and signal pins that go to one IC | Distance to the chip, length of each trace to the chip, side, board edge, plane edge, connectors, ground beneath it, signals beneath it and near it. For an oscillator module, also those of a clock for its output |
| `memory_lane` | Eight data lines from one memory to one other IC, with a strobe. The text before `DQ`, `DQS` or `DM` separates two memories, such as `DDR0_` and `DDR1_` | Impedance, equal length, vias and layers, plane crossings, ground vias and their distance |
| `pair` | Two nets with opposite polarity in their names or pin names, the name of a fast interface, and the same two ends | Width, gap, uncoupled length, unpaired vias, spacing, skew, differential impedance, plane crossings, ground vias and their distance |
| `clock` | The net name of a clock, the pin name of a clock on an IC, or a resistor to the output of an oscillator. The line goes to two parts, also through a resistor. A pin with several functions, such as `P1.7/SCK`, is not sufficient. The clock of an I2C or SMBus bus does not count | Board edge, layers, spacing, plane crossings, ground vias and their distance |
| `reset` | The net name or pin name of a reset | Board edge, plane crossings |
| `protection` | The name of a protection part, a ground pin, and a net that goes directly to a connector | Distance to the connector, order of the path, side branches, trace width, distance of the ground via. For a common-mode choke: copper beneath it |
| `isolation` | The name or pins of an isolation part or two grounds, pads in two rows, and no common net or conducting part between the two sides. A resistor of 1 Mohm or more does not conduct. A supply module can show its sides with two grounds or with the names of its mains pins. An IC with a switch pin is not such a module. A relay shows them with its coil, and a current sensor with its pins `IP+` and `IP-`. An isolated gate driver shows them with its two ground pins, also if one of them is a switch net. If only these pins show it and the name does not, the match is possible. This is also so for an unknown name with a ground such as `AGND` or `DGND`, because a converter from analog to digital has such grounds | Clearance, creepage, copper between the sides |
| `decoupling` | A supply pin of an IC and a capacitor from its net to ground | Distance to the pin, loop inductance, own ground via, thin connections |

The names of nets, pins, parts and values are only text that someone wrote. The rules look for common words in them. They do not use a list of boards or part numbers of one manufacturer, apart from common names of protection and isolation parts. No rule contains a limit for a layout.

## What a match says

- `facts` gives the evidence in sentences, such as "U2.6 has the pin name of a switch node".
- `missing` says which evidence is not there, or which obligation a complete match does not have. It can have several sentences. A match with incomplete evidence has `possible` set and proposes nothing. An engineer can still add the obligation.
- `examined` gives the number of parts, pads and nets, the parts of an unknown type and the IC pins without a name. A board without pin names gives few matches, and these numbers show why. No match never means that a board has no such circuit.

Every obligation from recognition is unconfirmed until an engineer accepts it. Recognition gives no limit. The layout profile supplies one with its source, or the obligation stays an open question.

The same board gives the same matches, obligations and texts on every run, also if the file has its parts in another order. The rules read the parts in the order of their references, the nets in the order of their names, and the pads of a net in the order of their parts. If a part moves, the obligations stay the same. If the value of a part in the evidence changes, the text changes, so an earlier decision of an engineer ends and the obligation is a question again. An obligation that two circuits need is proposed one time, with the evidence of the first circuit.

## Identity of an object

A decision about C12 must end if C12 is another part, is not fitted or moves to another net. So each object of an obligation has an identity: a hash of what the object is in the design and of its nets. `cp_recog_identity` gives it, also for the obligations of an agent. Use no other method, because two methods give two hashes.

| Object | The identity covers |
| --- | --- |
| Part | Its data: the footprint name with its library, the value, the fields with a part number such as `MPN` or `LCSC`, and the mark "do not populate". Also the net of each pin |
| Pin | The data of its part, and the net of this pin |
| Net | Its name, and its pins with the data of their parts |
| Net as a reference, such as ground | Only its name |
| Zone with copper, track or via | The name of its net |
| Rule area | Its name, layers, keepout settings and outline |

The position, the angle and the side of a part are not in it. An object that is not on the board, a schematic symbol, or one of two parts with the same UUID has the identity 0, which means "not known". A net with such a part also has 0.

The caller has the round of the obligation set: `cp_obl_derive_begin`, `cp_recognise`, the drafts of the handoff, `cp_recog_identify` and `cp_obl_derived`.

## Objects of the obligations

A check that measures an obligation gets its objects by role:

| Obligations | Objects |
| --- | --- |
| Loop of a converter | Subjects: pads in the order of the loop. An IC with several channels gives the pins of this channel, and a power pin such as PGND comes before AGND. Capacitor, high element, switch node, low element, shunt if there is one, ground of the capacitor. Serves: the switch net. A buck-boost converter has two loops: one at its input for the first switch node, and one at its output for the second. A switch net with two diodes to two outputs has one loop for each. Of transistors in parallel, the loop has the first by reference, and a transistor comes before a diode beside it. If a controller and another IC with the transistors are at the switch net, the loop has the pins of the other IC. A low transistor with a shunt to ground comes before a diode beside it, and a controller with transistors outside it is never the low element. If two or more supply pins of the IC can be the input of the switches, the feedback divider, the pin name or the output decides. If nothing decides, or if the only known supply is for the logic, such as `VIO`, no loop is proposed and the match says so. |
| Feedback net of a converter | Subject: the feedback net. Away from: the switch nets and the inductor. A pin that senses directly at the output, such as `VOS`, has the output net, so this distance does not apply. If the IC has only such a pin, a person checks its trace (`general.person_check`). The IC is the one at the switch net, or else the one that drives the gate of the transistor. If it has no feedback pin with a known name, the match says so. |
| Loop of a gate driver | Subjects: pads in the order of the loop. Driver output, both pads of the resistor, gate, source, both pads of a shunt to ground, return pin of the driver. The return pin is `COM` or a power pin such as `PGND` before a logic ground such as `VSS`, and `VS` or `HS` for a high-side output. It is not a pin that measures. If only pins with other functions are on the net, nothing shows which one is the return, and the match says so. A driver with one output to switch on and one to switch off, such as `OUTH` and `OUTL`, has two loops. |
| Pair | Subjects: positive net, negative net, then the next two nets after series parts, and so on. If the net names and the pin names have different polarities, the net names decide. With more than two nets, the rank of a net is its line: line 1 has the net name that is first in byte order. If the names do not show the lines after a choke, the match says so and nothing compares the two lines. |
| Common-mode choke | Subjects: the pins of one side. Serves: the pins of the other side. |
| Pair, clock and memory lane: distance to other signals, ground vias | The same subjects. Reference: the return net, which is the ground net with the most pads of an IC on the line, or else of a connector, or else of the board. Without a ground net, these obligations are not proposed and the match says so. |
| Memory lane | Subjects: data nets, then the mask net. Without a mask net, the match says so. For matching, plane crossings and ground vias also the strobe nets. |
| Decoupling | Subject: the capacitor pads. Serves: the supply pin. Reference: the ground net. |
| Crystal, distance to the chip | Subject and serves alternate: a pad of the crystal, and the pin that it goes to. |
| Crystal, trace length | Subject: one net of the crystal, or the net from its series resistor to the chip. The straight distance does not show a detour. |
| Crystal, other rules | Subjects: the crystal, its load capacitors, its series resistors and its nets. Serves: the nets of an oscillator module that leave it, such as its output, its control pin and its filtered supply, and the net behind a series resistor. Reference: the ground net. For the distance to connectors, "away from" names each connector with a reference other than J, P, CN, CON, CONN, USB or JST, such as X1. A check finds the others by the reference. |
| Sense resistor | Subjects: the pads of the resistor where the sense lines start. If one end has a large and a small pad, it is the small one. If both are equal, both are named and the match says so. Serves: the two pins that measure. Each IC that measures at the resistor has its own obligations. |
| Isolation | Subjects: all parts across the same barrier, such as two optocouplers and a capacitor, in the order of their references. References: one net for each side, the ground, or else a supply, or else the net with the most pads. A side can have more than one part, so the ground of an isolated gate driver with a floating output is the ground of the transistors, not the switch net. If one side of a part has several ground nets that nothing connects, such as an optocoupler with two outputs, each pair of circuits has its own obligations, and the match says that the part connects to more than two circuits. |

## Known limits

- **Not recognised:** flyback, forward and SEPIC converters, charge pumps, modules with a built-in inductor, fuses, RS-485 pairs with only the names A and B, and memory lanes with a series resistor in each line.
- **Protection** counts only if the part is directly on the net of a connector. A part after a filter or resistor is a possible match. So is a varistor between line and neutral, because no rule applies without a ground.
- **Old memories** without a strobe give a possible memory lane, because no length rule applies without one.
- **Two transistors in one part** are separate only if their pins have a digit, such as S1 and S2, or S1/D2 for a joined pin. Without digits, all pins count as one transistor. If two gates and two sources without digits are on different nets, the gate driver is only a possible match.
- **Parts that are not fitted:** a resistor, capacitor, inductor, ferrite bead or diode with the mark "do not populate" does not count. An IC or connector with this mark keeps its obligations, because somebody can fit it later.
- **Several amplifiers in one IC** with equal pin names, such as two pins `+` and two pins `-`: the names do not say which two pins are one amplifier. If one end of the sense resistor is ground, the obligations name only the pin at the other end. If not, the match is only possible.
- **Inverting converters** have their inductor from the switch node to ground. Their loop has two capacitors, and no obligation for it is proposed. The match says so. The other obligations of a converter are proposed. If the switch pin has the name of an output, such as `OUT`, an inverting converter is not found.
- **Converters without an IC of their own:** a transistor from the supply that a processor switches, with a diode to ground and an inductor, is only a possible match, because a switch for a load can have the same parts.
- **Capacitor at a switch net:** a converter whose controller has no pin on the switch net is not found if a capacitor goes directly from this net to ground. A capacitor with a resistor in series has no effect. A half bridge without an inductor and with a capacitor from its output to ground is found only if a gate driver has its return pin on this net, such as `VS`, `HS` or `SW`. For the return pins `VS`, `TS` and `SH`, the driver also needs a pin for the high output or its supply, such as `HO`, `TG`, `VB`, `HB` or `BST`. Without one, `VS` is a supply pin. `OUT` and `BRIDGE` count if the driver has no pin such as `SW`. If the return pin has another name, such as `VSSA`, the gate loop of the high transistor is not found, because the transistor looks like a load switch.
- **Diodes with an unknown series:** the names of Zener and protection diodes come from the diodes in KiCad's libraries. A diode of another series counts as a normal diode.
- **Isolation parts with several inputs** and no ground pin on their input side, such as an optocoupler with two or four channels: the obligation names one net of this side. An engineer adds the other inputs if they are in different circuits.
- **Other names of switch pins:** a converter with a name that the rules do not know, such as `DCC`, is only a possible match if a diode goes from the switch net to ground. Without this diode it is not found.
- **Isolated modules** without a name such as "converter" or "isolated" are not known to isolate. If only such a module connects two grounds, an isolator between them is a possible match.
- **Transformers** with the reference letter T are not recognised, because the letter is also usual for transistors.
- **Pins for alternating current:** a net is not a supply if it goes to the pins `L` and `N`, `AC/L` and `AC/N`, or two pins such as `AC` on different nets of one part. A module with other names, such as `~`, can have a false match for decoupling at a capacitor to the protective earth.
- **Coils with the pin `L1` of an IC** that has no other pin name of a converter are not found, also if the IC is a converter.
- **Decoupling:** the obligations for the value and the order of several capacitors are not proposed, because the board does not say which values the IC needs.
- **Supplies in distances to other signals:** a check takes a supply with a feed-forward capacitor for a signal. The obligation does not name such supplies, so the check can show a failure that is not one. It does not hide a failure.
- **Barriers with a middle net:** two capacitors in series across a barrier, with their middle on another net, are not subjects of its obligation.
- **Gate drivers with other output names:** a driver whose output has the name `OUT` and whose inputs are `IN+` and `IN-`, such as FAN3111 or TLP250, is not found.
- **ICs without pin names:** an optocoupler or another part without pin names gives at most a possible match for the parts beside it, because nothing shows if it isolates.
- **Relays:** if no diode or transistor shows the coil, the match is only possible. The contacts of a relay with two or more contact sets can be in different circuits, for example mains and a signal. The obligation names one net of the contacts, and sentences name the others. An engineer adds the obligations for the other circuits.
- **Parts with more than two circuits:** the check of one pair of circuits is incomplete, because the part also has pins in a third one.
- **Supply modules with more than two grounds** whose pads do not show the two sides are only a possible match.
- **Memory lanes:** at most 64 lanes of one IC. If two nets have the name of the same line, or one net connects to two lines, the lane is only possible.
- **Transistors back to back** between two supplies are a switch, so they get no gate loop. This is also so for two transistors with one source net and a controller without a logic input.
- **Half bridges between a positive and a negative supply**, as in an audio amplifier, are not found. Their gate loops are.
- **Half bridges with a P transistor** on a rail without the name of a supply are not found, because two transistors with a common drain can also protect a battery.
- **Split outputs `HOH`, `HOL`, `LOH` and `LOL`** of a gate driver, and the gate pins `TG` and `BG` of a power block with the reference letter Q, are not known.
- **Low transistors with a shunt and a resistor of 0 ohm to ground** give no half bridge without an inductor, and their gate loop does not name a return pin.
- **A comparator with its reference from a divider** can look like an amplifier that measures at ground through the lower resistor.
- **Nets with a voltage in their name:** the pins and parts of the net show if `3V3_LCD` is a supply or a signal. Without a power pin or a capacitor to ground, it is a signal. A net such as `3V3_SW` or `VBAT_SW`, with the voltage first, is a supply if it has a capacitor to ground, unless an IC has a signal pin on it.
- **Two ground nets**, such as `PGND` and `GND`: a loop from one to the other names a shunt between them. It does not name a net tie, a resistor of 0 ohm or another connection, and the match says so.
- **Test points on a sense line** are not named, because nothing shows if a test point is on the sense line or on the power path. An engineer adds them to the obligation if a check counts their copper.
- **Shunts in parallel:** each one has the obligations of the sense lines. The loop of the converter goes through the first by reference.
- **Capacitors of a floating supply**, such as that of a high-side gate driver, get no obligation for decoupling, because their other end is a switch net and not ground.
- **Limits of one circuit:** 32 transistors and diodes at one switch net, two supplies that its diodes go to, four ICs that measure at one resistor, four load capacitors on one net of a crystal, 48 connector pins on one protected net, and 12 sentences of evidence. A circuit with more has a sentence in `missing`.
- **Limits of size:** 65,536 nets, 262,144 pads, 16,384 parts, 6,144 matches and 16,384 obligations. A board that needs more gives an error and must not be saved. The KiCad demonstration board with the most obligations has 1,508 parts and 2,688 obligations.

## False matches

`copperline-recognise-tests` fails on each match that is not in the expected list and on each expected match that is missing.

| Test data | Matches | False | Missed |
| --- | --- | --- | --- |
| 186 circuits and 87 look-alikes in the unit test, each in four orders of the parts | All expected | 0 | 0 |
| `fixtures/recognition/common-circuits.kicad_pcb` | 24 | 0 | 0 |
| `fixtures/recognition/look-alikes.kicad_pcb` | 3, and 10 possible | 0 | 0 |

These boards were made for the rules, so they do not show the error rate on other boards. The 19 KiCad demonstration boards are a better test, because other people made them. The rules give 904 matches and 38 possible matches there. An agent read the list of matches and compared the doubtful ones with the nets of the board. No engineer did this. Missed circuits were not counted. The work found these causes of false matches. Each one is now corrected and has a look-alike or name test:

- the package in a value, such as `R1206_10K`, read as a resistance;
- clock requests, debug clocks and I2C clocks taken as fast clocks;
- the hold pin of a serial flash taken as a reset;
- the gate pin of an ideal-diode controller taken as a gate driver;
- series capacitors of one pair matched to the net of another pair;
- a load switch with its driver in one dual transistor taken as a half bridge.

The first two independent reviews found more by reading the rules. False matches: a value such as `1 k` read as 1 ohm, a hot-swap controller taken as a gate driver, and a debug line taken as a clock. Wrong objects: the pins of another channel of a converter, a current monitor or a dual transistor, and a feedback distance for a converter with a fixed output. A third review compared the rules with the pin names in the KiCad 10 symbol libraries. It found wrong or missing results for a converter with both `FB` and `VOS`, for two amplifiers with equal pin names, for a monitor with names such as `IN-1`, and for converters with the names `VBAT`, `L` or `SwE`. A fourth review looked for wrong objects. It found lanes of two memories in one lane, a barrier with the wrong side or without its optocouplers, converter loops at the wrong supply pin, oscillators without some of their nets, chokes without their sides, and results that changed with the order of the parts. A fifth review used circuits from data sheets. It found loops at the wrong pin for an IC with `VIN` beside `VINA`, wrong pads of a sense resistor with four pads, isolated gate drivers without an isolation match, more results that changed with the order of the parts, and limits that removed objects without a sentence. The comparison of the demonstration boards after these corrections showed pairs with their two nets in the wrong order. A sixth review used more circuits from data sheets. It found loops through a controller instead of its low transistor and shunt, sense pins of another channel, isolated supplies with all pins in one line, a memory lane without its mask, and four kinds of false converters. A test with a typical circuit for each motor driver, controller and isolated supply in the KiCad libraries then found supplies with their input at one end of two rows. A seventh review found signals with a voltage in their names, such as `SW_3V3`, taken as supplies, and gate loops that returned at the logic ground of the driver. A test that adds a voltage to the name of each signal in all circuits then found the same fault in more circuits, such as crystals and relays. A test with changed boards found that a shunt between two ground nets stopped the search. An eighth review found switched supplies, such as `3V3_SW`, taken as signals, protection diodes and pins without names that made false converters, and parts between three circuits with only one barrier. The comparison of the demonstration boards after these corrections showed two transistors that protect a battery, taken as a half bridge. A ninth review found the line `USB_DM` taken as the mask of a memory, Zener diodes of other series taken as the diode of a converter, an output with a normal diode taken as a converter without other evidence, and a half bridge that was not found because of a small capacitor at its output. A test with each diode of the KiCad libraries now checks the names of the series. A test with the outputs of about 1,000 other ICs from these libraries then found linear regulators, and switches for loads with a delay capacitor at `CT`, that were taken as converters. A tenth review found the supply pin `VS` of an ideal-diode controller taken as the return pin of a gate driver. An eleventh review found that the correction of this fault lost half bridges of drivers with other pin names. It also found the mains pin `AC/L` of a supply module taken as a switch pin, and a hot-swap controller taken as a converter. Tests with all gate drivers, mains modules and hot-swap controllers of the KiCad libraries then found more pin names, and an ideal diode with a compensation pin that was taken as a converter. A twelfth review found a rectifier with four transistors taken as two half bridges, a time that grew with the square of the pins of one part, and a supply pin `VS` that lost its decoupling.

The number of matches does not show wrong objects. So `fixtures/recognition/circuit-obligations.txt` has each obligation of each small circuit with all its objects, and the test compares them. An agent read each line and compared it with its circuit.

`.github/checks/board-recognition.sh` counts the matches on these boards again and compares them with `fixtures/recognition/demo-boards.txt`. The test program `copperline-recognise-tests` must be in the directory of the engine. It takes about half a minute and needs KiCad and network access:

```sh
.github/checks/board-recognition.sh build/engine/copperline
```

If you find a false match, add a small circuit to the look-alikes in `engine/tests/recognise_cases.c` first. Then correct the rule. `copperline-recognise-tests --lists` prints the obligations of all circuits. Examine each changed line before you copy it to `circuit-obligations.txt`.
