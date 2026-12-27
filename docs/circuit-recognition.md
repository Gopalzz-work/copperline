# Recognition of circuits

Copperline finds common circuits on a KiCad board and proposes their layout obligations. It needs only the board file. A schematic, a Phase 1 manifest or a stated limit is not necessary.

`engine/src/recognise.h` is the interface: `cp_recognise` reads a [board index](kicad-board-format.md#the-index-in-c) and adds obligations to a set. No command uses it yet. The checks of the board and the decisions about each obligation are in [issue #56](https://github.com/Gopalzz-work/copperline/issues/56).

## What it finds

| Kind | What starts a match | Obligations |
| --- | --- | --- |
| `converter` | An inductor from a switch net to an output, or a half bridge without an inductor, for example for a motor. The switch net has a pin with the name of a switch pin, or transistors and diodes to a supply and ground. A pin such as `OUT`, `S` or `SwE` also counts if a diode shows that it switches and the IC controls the voltage. A diode with the name of a protection part or a Zener diode does not show that a pin switches. A transistor with only resistors, capacitors or diodes at its gate does not switch, and a diode across the inductor shows the coil of a relay or a valve. A pin `L1` counts only if it gives power or if the IC has another pin of a converter | Length and layers of the loop with the switched current, area of the switch node, distance of the feedback net, copper width, current density and vias of the power path |
| `gate_driver` | An output with the pin name of a gate drive that goes to the gate of a transistor, directly or through a resistor. An output such as `OUT` counts if the IC has a logic input and no amplifier input, or the pins of a controller, such as `RT/CT`. A transistor between a supply and a net with a capacitor to ground is a load switch and not a match | Length and layers of the gate loop, copper width and current density of the gate net |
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

This evidence only starts a match. [The next section](#when-a-match-is-certain) says when a match is certain and gets obligations.

The names of nets, pins, parts and values are only text that someone wrote. The rules look for common words in them. They do not use a list of boards or part numbers of one manufacturer, apart from common names of protection and isolation parts and a small table of dual diodes. No rule contains a limit for a layout.

## When a match is certain

Each match starts as a possible one. `engine/src/recognise_proof.c` has a list of conditions for each kind, and only its function `cp_rc_match_certain` makes a match certain. The rules must prove each condition of the list from the pins, nets and values of the board. If one condition has no proof, the match stays possible and has no obligation, and `missing` says which condition it is. An unknown pin name, a part that the rules cannot explain and two possible readings prove nothing.

An object in an obligation is the same object that a condition proved. The rule that proves a capacitor, a pin or a ground net writes it in the list of proven objects of the match. This list is closed when the match becomes certain, and an obligation can take its objects only from this list. No code selects a pin, a part or a net after the proof. So a nearer capacitor to another ground does not take its place. This is also true for a capacitor of an earlier run: it stays only if it still has the proven ground. If a match is certain but nothing proves one object, such as the return net of a clock, the match does not have the obligations with this object, and `missing` says so.

A converter is an example. Its feedback net is that of a feedback pin with a resistor to the proven output. In a step-down converter, the output is the net behind the inductor. In a step-up converter, an inverting converter or a converter with two switch nodes, it is the supply that receives the current. A transistor at one side of the switch net and a diode at the other side show the direction. If they do not, for example with two transistors, the names of the supply pins must show it, such as `VIN` and `VOUT`. A pin that measures the input, such as `ADJ` for the current limit of LM25085, can have the name of a feedback pin, but no obligation names its net. A pin such as `FB` for the compensation has the same kind of name, but no resistor to the output, so no obligation names its net. The obligation for the feedback net is absent, and `missing` says so, if nothing shows which side is the output, if only another pin such as `VOUT` reads it, or if two feedback pins on two nets read it and their names fit equally.

| Match | Conditions |
| --- | --- |
| Converter with an inductor | 1. The switch net has a switch pin, or transistors and diodes that an IC with the pins of a converter drives. 2. The inductor goes to an output with a capacitor to ground, or to a second switch pin of the same IC. 3. For each transistor and diode at the switch net, the names show its pins and its direction, and its other end is at the supply or the ground of the loop. 4. The rules can explain each other part at the switch net: the inductor, a capacitor to ground or to a resistor, the capacitor for the supply of a high output, a resistor of more than 1 ohm, or an IC pin that switches, measures or returns. 5. The output of a driver goes to each gate. 6. The switched current has one supply. A transistor or a diode at the switch net goes there. If the IC has one transistor with the pin names of a transistor, such as `S` and `D`, its other pin is there, directly or through a sense resistor. If the IC has both transistors, one of its supply pins, such as `VIN`, `PVDD` or `PMID`, is there and it measures the voltage behind the inductor. Or its output pin is there and its input pin is at the inductor. The IC can also have no input pin, if the names of all its pins show that. If a diode goes from the IC to the supply, the IC measures this supply or takes its own power before the inductor. 7. The loop is complete: its capacitor, and the pins of the high and the low element. The two elements are not both diodes, and a pin of an IC has the name of a supply or a ground and the correct channel. The capacitor goes from this supply to the ground net of the low element, or a sense resistor connects this ground net to that of the capacitor. No other ground pin of the IC on another net fits as well |
| Inverting converter | The conditions 1, 3, 4 and 5. The inductor goes to a net with the name of a ground, no part goes from the switch net to ground, and a part goes to another supply |
| Half bridge without an inductor | The conditions 3 to 7. The driver has its return pin at the middle, or a logic input with a signal |
| Gate driver | 1. The IC has an output for a gate. 2. The names show the gate, the source and the drain of one transistor. 3. A signal switches the transistor: a logic input of the IC has a signal net that is not at the transistor, the IC controls a supply, or the transistor is at the switch net of a certain converter. 4. The supply agrees with the return: a supply pin of the IC has a capacitor to the return net, or the return is ground and the pin is on a supply. The output for a P transistor returns at the supply pin itself. 5. The return pin has a known name and is at the source, or behind a sense resistor. 6. The transistor switches: it is at the switch net of a certain converter, or it is a low transistor and its drain is a signal without a capacitor to ground |
| Sense resistor | The value is at most 1 ohm, or the name is that of a shunt. The names show one pin of an amplifier or controller for each end. If one end is at ground, the pin for the other end is sufficient, and the obligations name only this pin. If the IC has the same two pin names for two amplifiers, and their pins are on different nets, the names do not show the pins of one amplifier. The match is then only possible, unless one end is at ground: the pin for the other end is on the net of the resistor itself, so it does not matter that the IC has a second pin with its name |
| Thermal pad | The pad has four times the area of each other pad, or two times for a tab. It is between the other pads, or the footprint has a word such as `1EP`, `DPAK` or `TabPin2` |
| Crystal | Two of these: a frequency or the name of a crystal, the oscillator pins of the IC, load capacitors. The two signal pins go to one IC. With the names of oscillator pins, another IC can be at one of the two nets, because it only listens. Without these names, no other IC is there |
| Oscillator module | Two of these: a frequency or the name of an oscillator, a clock input of the IC with the name of an oscillator pin, a supply of the module. Its output goes to one IC and to no other one |
| Memory lane | Eight data lines from an IC to one other IC or connector, and a strobe. No line has two nets and no net has two lines |
| Pair | The name of a fast interface, the same two ends, and no more series parts than the rules can follow |
| Clock and reset | The name of the net, of a pin or of an oscillator output. A clock goes to two parts |
| Protection | The name of a protection part, a pin at ground, and a net that goes directly to a connector. For a common-mode choke: the name, and nets that show its two sides |
| Isolation | The name of an isolation part, or a known ground and a capacitor on each side of the two rows. The pads or pins show the two sides, and no other part connects them |
| Decoupling | A supply pin, and a capacitor from its net to the net of a ground pin of the same IC. An input or another pin at ground does not count. If the supply has capacitors to several grounds of the IC, the names must show one ground for each supply pin, such as `AVDD` and `AGND` |

**Power paths.** A transistor in a load switch, an ideal diode, an OR-ing controller, a hot-swap controller or a protection against the wrong polarity connects two nets that are not switch nets. So it does not have the condition 6 of a gate driver, also if its nets have automatic names, such as `Net-(BT1-+)`, and no capacitors. With a gate output and a pin `OUT`, a pin `IN` of an IC is the start of a power path and not a logic input.

**Transistors and diodes.** One function for each decides which pins belong to one transistor or diode, and all rules use it. In a package with two diodes, the pins need numbers, such as `A1`, `K1` and `K1/A2`. Pins without numbers count only if all anodes have one net, all cathodes have one net, and only one of the two sides has more than one pin. A package without pin names is only possible, because the position of the pins says nothing. These parts are in a table with their pins 1, 2 and 3, because KiCad gives them no names, or wrong ones, as for BAV99:

| Part | Pin 1 | Pin 2 | Pin 3 | Source |
| --- | --- | --- | --- | --- |
| BAT54A, BAT54AW | Cathode 1 | Cathode 2 | Both anodes | Nexperia BAT54A, 1 July 2022; BAT54W series, Rev. 3, 20 November 2012 |
| BAT54C, BAT54CW | Anode 1 | Anode 2 | Both cathodes | Nexperia BAT54C, 1 July 2022; BAT54W series, Rev. 3, 20 November 2012 |
| BAT54S, BAT54SW | Anode 1 | Cathode 2 | Cathode 1 and anode 2 | Nexperia BAT54S, 1 July 2022; BAT54W series, Rev. 3, 20 November 2012 |
| BAV99, BAV99W | Anode 1 | Cathode 2 | Cathode 1 and anode 2 | Nexperia BAV99 series, Rev. 8, 18 November 2010 |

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
| Loop of a converter | Subjects: pads in the order of the loop. An IC with several channels gives the pins of this channel, and a power pin such as PGND comes before AGND. Capacitor, high element, switch node, low element, shunt if there is one, ground of the capacitor. Serves: the switch net. A buck-boost converter has two loops: one at its input for the first switch node, and one at its output for the second. A switch net with two diodes to two outputs has one loop for each. Of transistors in parallel, the loop has the first by reference, and a transistor comes before a diode beside it. If a controller and another IC with the transistors are at the switch net, the loop has the pins of the other IC. A low transistor with a shunt to ground comes before a diode beside it, and a controller with transistors outside it is never the low element. If two or more supply pins of the IC can be the input of the switches, the feedback divider, the pin name or the output decides. If nothing decides, or if the only known supply is for the logic, such as `VIO`, the match is only possible. |
| Feedback net of a converter | Subject: the feedback net. Away from: the switch nets and the inductor. A pin that senses directly at the output, such as `VOS`, has the output net, so this distance does not apply. If the IC has only such a pin, a person checks its trace (`general.person_check`). The IC is the one at the switch net, or else the one that drives the gate of the transistor. If it has no feedback pin with a known name, the match says so. |
| Loop of a gate driver | Subjects: pads in the order of the loop. Driver output, both pads of the resistor, gate, source, both pads of a shunt to ground, return pin of the driver. The return pin is `COM` or a power pin such as `PGND` before a logic ground such as `VSS`, and `VS` or `HS` for a high-side output. It is not a pin that measures, an input or another output. If only pins with other functions are on the net, nothing shows which one is the return, and the match is only possible. A driver with one output to switch on and one to switch off, such as `OUTH` and `OUTL`, has two loops. |
| Pair | Subjects: positive net, negative net, then the next two nets after series parts, and so on. If the net names and the pin names have different polarities, the net names decide. With more than two nets, the rank of a net is its line: line 1 has the net name that is first in byte order. If the names do not show the lines after a choke, the match says so and nothing compares the two lines. |
| Common-mode choke | Subjects: the pins of one side. Serves: the pins of the other side. |
| Pair, clock and memory lane: distance to other signals, ground vias | The same subjects. Reference: the return net, which is the only ground net that all ICs, connectors and oscillators on the line have. A part without a ground does not count. If no part has one, it is the only ground net of the board. Without exactly one such net, these obligations are not proposed and the match says so. |
| Memory lane | Subjects: data nets, then the mask net. Without a mask net, the match says so. For matching, plane crossings and ground vias also the strobe nets. |
| Decoupling | Subject: the capacitor pads. Serves: the supply pin. Reference: the ground net. |
| Crystal, distance to the chip | Subject and serves alternate: a pad of the crystal, and the pin that it goes to. |
| Crystal, trace length | Subject: one net of the crystal, or the net from its series resistor to the chip. The straight distance does not show a detour. |
| Crystal, other rules | Subjects: the crystal, its load capacitors, its series resistors and its nets. Serves: the nets of an oscillator module that leave it, such as its output, its control pin and its filtered supply, and the net behind a series resistor. Reference: the ground net. For the distance to connectors, "away from" names each connector with a reference other than J, P, CN, CON, CONN, USB or JST, such as X1. A check finds the others by the reference. |
| Sense resistor | Subjects: the pads of the resistor where the sense lines start. If one end has a large and a small pad, it is the small one. If both are equal, both are named and the match says so. Serves: the two pins that measure. Each IC that measures at the resistor has its own obligations. |
| Isolation | Subjects: all parts across the same barrier, such as two optocouplers and a capacitor, in the order of their references. References: one net for each side, the ground, or else a supply, or else the net with the most pads. A side can have more than one part, so the ground of an isolated gate driver with a floating output is the ground of the transistors, not the switch net. If one side of a part has several ground nets that nothing connects, such as an optocoupler with two outputs, each pair of circuits has its own obligations, and the match says that the part connects to more than two circuits. |

## Known limits

The rules read names. If a pin, net or part has a name that the rules do not know, its circuit can be absent from the result, and no sentence says so. So an engineer must compare the list of matches with the schematic. The examples below are not complete.

- **Not recognised:** flyback, forward and SEPIC converters, charge pumps, modules with a built-in inductor, fuses, RS-485 pairs with only the names A and B, and memory lanes with a series resistor in each line.
- **Protection** counts only if the part is directly on the net of a connector. A part after a filter or resistor is a possible match. So is a varistor between line and neutral, because no rule applies without a ground.
- **Memories with other names of data lines:** only lines with `DQ` and a number count, also with `U` or `L`, such as `DQL3`. Lines with `D` and a number do not count. A flash with `SIO0` to `SIO7` gives no lane.
- **Old memories** without a strobe give a possible memory lane, because no length rule applies without one.
- **Two transistors in one part** are separate only if each gate name has a number or a letter, such as `G1` and `G2`, or `GN` and `GP`. The other pins need the same mark: `S1`, `D2` or `S1/D2`. Two gate pins without a mark are two transistors that nothing separates, also if they are on one net. A pin with a connection and an unknown name can be another gate or source, so the match is also only possible, unless it has the net of the drain. A pin without a mark belongs to all transistors only if all pins with its function are on one net and the pins at the other ends have marks, such as `S` with `D1` and `D2`. In each other case, the names do not show the transistors. Then a half bridge, a converter or a gate loop with this part is only possible, also if a person sees it in the data sheet. Examples are the KiCad symbols with the pins `G S D S G D`.
- **Transistors without a pin `G`, `B` or `Gate`** and transistors without pin names: a converter with them is only possible, because a pin can be the gate. More than eight transistors in one part are also only possible.
- **One transistor with the source pins `S1` and `S2`**: the name with more pins is for the power. If the numbers of pins are equal, or if there are more than four such names, the match is only possible.
- **Two diodes in one part** without pin numbers, such as the KiCad symbols with the pins `A A K`, give only a possible converter if the two equal pins have two nets, also if a person sees the pins in the data sheet. The same is so for a part without pin names that is not in [the table](#when-a-match-is-certain).
- **Diodes without pin names:** a diode with two pins and no names has no known direction, so a converter with it is only possible.
- **Parts that are not fitted:** a resistor, capacitor, inductor, ferrite bead or diode with the mark "do not populate" does not count. An IC or connector with this mark keeps its obligations, because somebody can fit it later.
- **Several amplifiers in one IC** with equal pin names, such as two pins `+` and two pins `-`: the names do not say which two pins are one amplifier. A match that needs two of these pins is only possible. A shunt with one end at ground needs only one pin, and it can be certain.
- **Nets with more than 256 pads:** the rules do not examine all pads of such a net at a transistor or at its gate. If a rule needs them, the converter or gate driver is only possible, and `missing` names the net. The same is so for a transistor package with more than 256 pads.
- **Inverting converters** have their inductor from the switch node to ground. Their loop has two capacitors, and no obligation for it is proposed. The match says so. The other obligations of a converter are proposed. If the switch pin has the name of an output, such as `OUT`, an inverting converter is not found.
- **Half bridges with a fixed gate:** two transistors without an inductor are a half bridge only if both can switch. If a gate is on ground, on a supply or on the switch net, or if only resistors and capacitors to fixed nets hold it, there is no match.
- **Converters without a visible supply:** if the transistor of a converter with a diode goes to a net without a capacitor and without the name of a supply, the match is only possible.
- **Return of a gate driver:** the names `VS`, `HS`, `TS` and those of a switch pin are the return of an output for the high transistor, and never of an output such as `LO`. A ground pin is the return of an output such as `HO` only if the driver has no such pin on another net. A pin of another channel, an input, an enable or another output is no return. A supply pin is one only for a transistor at this supply. If no pin fits, the match is only possible.
- **Converters without an IC of their own:** a transistor from the supply that a processor switches, with a diode to ground and an inductor, is only a possible match, because a switch for a load can have the same parts.
- **Capacitor at a switch net:** a converter whose controller has no pin on the switch net is not found if a capacitor goes directly from this net to ground. A capacitor with a resistor in series has no effect. A half bridge without an inductor and with a capacitor from its output to ground is found only if a gate driver has its return pin on this net, such as `VS`, `HS` or `SW`. For the return pins `VS` and `TS`, the driver also needs a pin for the high output or its supply, such as `HO`, `GH1`, `TG`, `VB`, `HB` or `BST`. The output `HGATE` alone is not sufficient. Without such a pin, or with another return pin, `VS` is a supply pin. `OUT` and `BRIDGE` count if the driver has no pin such as `SW`. If the return pin has another name, such as `SA` or `BMA1`, the gate loop of the high transistor is only possible or not found, because the transistor looks like a load switch. A ground pin of a floating side, such as `VSSA` or `VEE2`, is the return if a supply pin of the driver has a capacitor to its net.
- **Ground nets with an unknown name:** a net counts as ground if its name says so. A net with a name of its own, such as `OUTN` or `COM_A`, does not, also if the ground pin of an IC is on it. Then most circuits on this ground are not found.
- **Diodes with an unknown series:** the names of Zener and protection diodes come from the diodes in KiCad's libraries. A diode of another series counts as a normal diode.
- **Isolation parts with several inputs** and no ground pin on their input side, such as an optocoupler with two or four channels: the obligation names one net of this side. An engineer adds the other inputs if they are in different circuits.
- **Half bridges of a processor:** if a processor, or an IC without the name of a gate output, drives the gates, the half bridge is only possible. This is also so for a gate transformer.
- **Dividers with several upper resistors:** the rules follow only one resistor from the feedback pin to the output. If the divider has two upper resistors in series, or if it starts behind a ferrite bead, the converter has no obligation for its feedback net, and `missing` says so.
- **Controllers with two transistors and no supply pin at the converter:** if the pin `VIN` of the controller is on another supply, nothing shows if the converter steps the voltage down or up. The converter can be certain, but it has no obligation for its feedback net.
- **Supply nets with an input pin and an output pin of one IC:** if the supply of the switched current has both, such as `BVIN` and `VOUT` of a power management IC on `VSYS`, the two names show opposite directions. The converter can be certain, but it has no obligation for its feedback net, and `missing` says so.
- **Converters without a measured output:** if the IC has both transistors and no pin such as `FB` or `VOUT` is at the output, the converter is only possible. Examples are the pins `VDCDC1` of a power management IC, and a power stage whose controller is another IC.
- **Converters without their diode:** the names of a step-down IC with one transistor do not say that it needs a diode. If the board has no diode at its switch net, the IC counts as one with two transistors, and its loop has the ground pin of the IC.
- **Return through a resistor:** if a resistor is between the return pin of a high output and the source, the gate loop is only possible.
- **High transistors outside a converter:** the gate loop of a high transistor that is not at the switch net of a certain converter, for example for a lamp, is only possible.
- **Slow switches at ground:** the names do not show how often a low transistor switches. A gate driver at such a transistor is certain, also if it switches a lamp one time each hour.
- **Other names of switch pins:** a converter with a name that the rules do not know, such as `DCC`, is only a possible match if a diode goes from the switch net to ground. Without this diode it is not found.
- **Isolated modules** without a name such as "converter" or "isolated" are not known to isolate. The names of the most common series, such as B0505S or TEN 5, are known. If their pins are in one line with equal gaps, if a capacitor connects a net of one row to the ground of the other row, or if one row has the input and the output, the rows are not the two sides, and the match of an unknown module is only possible. The match of an unknown part with two grounds is also only possible if one of its rows has no capacitor from another net to the ground of this row. If only such a module connects two grounds, an isolator between them is a possible match.
- **Transformers** with the reference letter T are not recognised, because the letter is also usual for transistors.
- **Pins for alternating current:** a net is not a supply if it goes to the pins `L` and `N`, `AC/L` and `AC/N`, or two pins such as `AC` on different nets of one part. A module with other names, such as `~`, can have a false match for decoupling at a capacitor to the protective earth.
- **Coils with the pin `L1` of an IC** that has no other pin name of a converter are not found, also if the IC is a converter.
- **Decoupling without a ground pin:** if the ground net of the capacitor is not at a ground pin of the IC, the match is only possible. Examples are an amplifier with two supplies, and a load switch whose only pin at ground is `R2`.
- **Decoupling with several grounds:** if the pin names do not show which ground is for a supply pin, such as `VDD` with `GND` and `VSS` on two nets, the match is only possible.
- **Converters without a known output pin:** a charger with its switches on `PMID` and the pin `SYS` at the output is only possible, because `SYS` is not a known output.
- **Clocks for two ICs:** an oscillator module at two ICs is only a possible `crystal`, because nothing shows which IC it must be close to. The `clock` match of its net does not change, if the name of the net or of a pin shows it.
- **Return net of a line:** if the parts of a clock, a pair or a memory lane have two common grounds or none, the obligations for ground vias are not proposed.
- **Decoupling values:** the obligations for the value and the order of several capacitors are not proposed, because the board does not say which values the IC needs.
- **Supplies in distances to other signals:** a check takes a supply with a feed-forward capacitor for a signal. The obligation does not name such supplies, so the check can show a failure that is not one. It does not hide a failure.
- **Barriers with a middle net:** two capacitors in series across a barrier, with their middle on another net, are not subjects of its obligation.
- **Gate drivers with other output names:** a driver whose output has the name `OUT` and whose inputs are `IN+` and `IN-`, such as FAN3111 or TLP250, is not found. An output with the names `OUT+` and `OUT-` is also not found. The outputs `HA1`, `LA1`, `HB1` and `LB1` of a driver for stepper motors, such as TMC5160, are not known. Its half bridges are found only without a capacitor from their outputs to ground.
- **Transistor modules** follow the same rule for `C1`, `E1` and `C2E1`. A source pin for the driver, such as `KE2`, counts only for its own transistor. If a module with several gates has such a pin without a number, or a pin with an unknown name, the gate loop is only possible. A power module with the reference `U` is an IC, and its half bridges and gates are not found. A half-bridge module with one pin for the lower collector and another pin for the upper emitter on the switch net, such as `E1` and `OUT`, has gate loops but no converter match. Other pins of a module, for example of a thermistor, are not in a loop. If the pin between the two transistors of a half bridge has another name, such as `MID`, the half bridge is only possible.
- **ICs without pin names:** an optocoupler or another part without pin names gives at most a possible match for the parts beside it, because nothing shows if it isolates.
- **Relays:** if no diode or transistor shows the coil, the match is only possible. The contacts of a relay with two or more contact sets can be in different circuits, for example mains and a signal. The obligation names one net of the contacts, and sentences name the others. An engineer adds the obligations for the other circuits.
- **Parts with more than two circuits:** the check of one pair of circuits is incomplete, because the part also has pins in a third one.
- **Supply modules with more than two grounds** whose pads do not show the two sides are only a possible match.
- **Memory lanes:** at most 64 lanes of one IC. If two nets have the name of the same line, or one net connects to two lines, the lane is only possible.
- **Transistors back to back** between two supplies are a switch, so they get no gate loop. This is also so for two transistors with one source net and a controller without a logic input.
- **Half bridges between a positive and a negative supply**, as in an audio amplifier, are not found. Their gate loops are.
- **Half bridges with a P transistor** on a rail without the name of a supply are not found, because two transistors with a common drain can also protect a battery.
- **Split outputs `HOH`, `HOL`, `LOH` and `LOL`** of a gate driver, and the gate pins `TG` and `BG` of a power block with the reference letter Q, are not known.
- **Low transistors with a shunt and a resistor of 0 ohm to ground** give no half bridge without an inductor, and their gate loop is only possible.
- **A comparator with its reference from a divider** can look like an amplifier that measures at ground through the lower resistor.
- **Nets with a voltage in their name:** the pins and parts of the net show if `3V3_LCD` is a supply or a signal. Without a power pin or a capacitor to ground, it is a signal. A net such as `3V3_SW` or `VBAT_SW`, with the voltage first, is a supply if it has a capacitor to ground, unless an IC has a signal pin on it.
- **Two ground nets**, such as `PGND` and `GND`: a loop from one to the other names a sense resistor between them. If only a net tie, a resistor of 0 ohm or another part connects them, a converter whose input capacitor is at the other ground is only possible.
- **Test points on a sense line** are not named, because nothing shows if a test point is on the sense line or on the power path. An engineer adds them to the obligation if a check counts their copper.
- **Shunts in parallel:** each one has the obligations of the sense lines. The loop of the converter goes through the first by reference.
- **Capacitors of a floating supply**, such as that of a high-side gate driver, get no obligation for decoupling, because their other end is a switch net and not ground.
- **Limits of one circuit:** 32 transistors and diodes at one switch net, two supplies that its diodes go to, four ICs that measure at one resistor, four load capacitors on one net of a crystal, 48 connector pins on one protected net, and 12 sentences of evidence. A circuit with more has a sentence in `missing`. A converter with more transistors, diodes or supplies is only possible.
- **Limits of size:** 65,536 nets, 262,144 pads, 16,384 parts, 6,144 matches and 16,384 obligations. A board that needs more gives an error and must not be saved. The KiCad demonstration board with the most obligations has 1,508 parts and 2,609 obligations.

## False matches

`copperline-recognise-tests` fails on each match that is not in the expected list and on each expected match that is missing.

| Test data | Matches | False | Missed |
| --- | --- | --- | --- |
| 289 circuits and 134 look-alikes in the unit test, each in four orders of the parts | All expected | 0 | 0 |
| 83,528 changed circuits in the long run of the property test | 47,524 certain converters and gate drivers, 57,796 certain matches for decoupling | 0 | Not counted |
| `fixtures/recognition/common-circuits.kicad_pcb` | 24 | 0 | 0 |
| `fixtures/recognition/look-alikes.kicad_pcb` | 3, and 10 possible | 0 | 0 |

These boards were made for the rules, so they do not show the error rate on other boards. The 19 KiCad demonstration boards are a better test, because other people made them. The rules give 890 certain matches and 52 possible matches there. An agent read the list of matches and compared the doubtful ones with the nets of the board. No engineer did this. Missed circuits were not counted. Before each condition needed a proof, the rules gave 904 certain matches and 38 possible ones on these boards. Fourteen matches are now only possible: two converters whose output no pin of the same IC measures or whose supply is not clear, the two supplies of two amplifiers that have no ground pin, six load switches whose only pin at ground is `R2`, a crystal and an oscillator that go to two ICs without oscillator pin names. The work found these causes of false matches. Each one is now corrected and has a look-alike or name test:

- the package in a value, such as `R1206_10K`, read as a resistance;
- clock requests, debug clocks and I2C clocks taken as fast clocks;
- the hold pin of a serial flash taken as a reset;
- the gate pin of an ideal-diode controller taken as a gate driver;
- series capacitors of one pair matched to the net of another pair;
- a load switch with its driver in one dual transistor taken as a half bridge.

Twenty-two independent reviews read the rules and used circuits from data sheets, the KiCad symbol and footprint libraries and transistor packages. They found wrong matches, missed circuits and wrong objects. [The regression properties](agents/regression-properties/recognise.md) list them with their tests. Up to the eighteenth review, a match was certain unless a rule found a reason against it. The nineteenth review found a dual diode with a common cathode whose loop went to the wrong supply, and ideal-diode controllers without capacitors taken as gate drivers. So the direction is now the opposite one: a match is possible until [each condition](#when-a-match-is-certain) has a proof. The twentieth review found an obligation for a capacitor that the condition did not prove: the nearest one, but at another ground. So the proof now gives its objects to the obligations. The twenty-first review found the same fault for the feedback pin: with BD9778F, the obligation named the compensation net `FB` and not the net `INV` of the divider. So the obligations now have no access to other objects than the proven ones. The twenty-second review found a pin that measures the input of a step-down converter and took the place of its feedback pin. So the output now needs its own proof.

`copperline-recognise-property-tests` does not use fixed examples. It takes 41 known circuits, with 24 transistor packages and 20 diode packages. Among the packages are symbols of the KiCad 10 libraries, seven kinds of transistor modules, and dual diodes with a common cathode, a common anode, in series and separate, in different pin orders, with and without names. Among the circuits are parallel transistors, converters with two outputs or clamp diodes, and power paths: load switches, ideal diodes, OR-ing controllers, a hot-swap controller and a protection against the wrong polarity. The test does these changes:

- It puts pins on other nets, and it exchanges the nets of each two pins of the package.
- It changes pin names of the package so that they say less, or say it with another word.
- It adds up to three capacitors to each supply, at random places and to three ground nets, and puts the ground pins of the circuit on these nets. A second run then has the obligations of the first one, after a move of the capacitors or with other ground nets.
- It adds a pin with the name of a feedback pin that measures the input, another supply or a signal, and it divides the upper resistor of the divider into two parts.
- It gives half of the nets an automatic name, such as `Net-(Q1-3)`, and removes a third of the capacitors at random. The random numbers are the same in each run.

Tables say which pins are one transistor or diode and which loops the circuit has, so the test does not read the names of the package. Each certain match must be a real circuit. Each loop must be closed: each pin of each capacitor, transistor, diode, resistor and IC must be the next one on the path of the current. A capacitor for decoupling must go from the net of its supply pin to a ground pin of the same IC, and all obligations of the match must name this capacitor and this ground. Each object of each obligation must be in the list of proven objects of its match. The feedback net of a converter must have a resistor to its output, which comes from the pattern and not from the rules. If only names or capacitors differ, each loop must also be in the table of the circuit, and a power path must have no certain match. The rules before the nineteenth review fail 57,714 times on the 100,686 boards of the first version of this test. The rules before the twentieth review fail 15,501 times on the 80,732 boards of the second version. The rules before the twenty-first review fail 3,522 times on the 81,854 boards of the third version. The rules before the twenty-second review fail 245 times on the 83,528 boards of this version.

The test has two runs:

| Run | Boards | What it covers |
| --- | --- | --- |
| Ordinary, in CTest | 9,339 | Each circuit in each package that can have it: complete, with two random sets of net names and capacitors, with more capacitors before and after a move, and with other grounds in two runs. Of the boards with one changed net, name or pair of pins, it takes one of 12 |
| `copperline-recognise-property-tests --long` | 83,528 | The same, all these changed boards, 24 random sets, three sets of more capacitors and four sets of grounds |

The ordinary run finds no failure with the current rules. It fails 22 times with the rules before the twenty-second review. On the 9,153 boards of the version before, it failed 426 times with the rules before the twenty-first review. On the 9,022 boards of an older version, it failed 12,562 times with the rules before the nineteenth review and 4,611 times with the rules before the twentieth one. The long run is not in CTest or in the hosted checks. After a change of a rule, start it by hand and write its numbers in this section.

What this test does not show:

- It has two or three transistors on each board. It has no module with six transistors.
- It changes one connection, one name or two pins at a time, and at random also net names and capacitors.
- It examines converters, gate drivers and decoupling only. The other nine kinds have no such test.
- It does not examine the facts in a match, apart from the part that switches a net. For the feedback net, it examines only that the net has a resistor to the output. It does not say if a missing obligation for this net is correct.
- Its ICs have one ground pin or two, and only names from a table. It has no supply pins for an analog and a digital part, no sense resistor between two grounds and no net tie. The unit test has these circuits.
- It does not say if a possible match could be certain. It counts only missing loops, and only on boards where the names and the main capacitors are complete.
- It makes its boards from text. It does not read a board file, and it does not examine if the nearest one of two correct capacitors is selected. The unit test does that.
- A wrong pin name, for example `S1` for the source of transistor 2, gives a wrong match. The rules cannot find that.

The number of matches does not show wrong objects. So `fixtures/recognition/circuit-obligations.txt` has each obligation of each small circuit with all its objects, and the test compares them. An agent read each line and compared it with its circuit.

`.github/checks/board-recognition.sh` counts the matches on these boards again and compares them with `fixtures/recognition/demo-boards.txt`. The test program `copperline-recognise-tests` must be in the directory of the engine. It takes about half a minute and needs KiCad and network access:

```sh
.github/checks/board-recognition.sh build/engine/copperline
```

If you find a false match, add a small circuit to the look-alikes in `engine/tests/recognise_cases.c` first. Then correct the rule. `copperline-recognise-tests --lists` prints the obligations of all circuits. Examine each changed line before you copy it to `circuit-obligations.txt`.
