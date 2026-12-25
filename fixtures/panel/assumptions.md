# Assumptions of the example panel

Revision A. Each statement needs the decision of a person.

| Id | Assumption | Effect if it is wrong |
| --- | --- | --- |
| A-01 | Each part, each rating and each test standard is synthetic. | You cannot buy or make this panel. |
| A-02 | The adapter gives 4.75 V to 5.25 V at not less than 1 A. | The logic rail or the budget of the input is wrong. |
| A-03 | The amplifier has no offset and no input current in the simulation. | Each monitor has a larger error. |
| A-04 | The output of the amplifier reaches 2.63 V with a supply of 4.7 V. | Monitor A stops below half of the 5 V rail. |
| A-05 | The regulator starts at 3.6 V and has a soft start of not more than 1.5 ms. | SEQ-01 can fail. |
| A-06 | The regulator has 180 K/W on four layers of copper. | THM-01 can fail. Only a measurement can show this. |
| A-07 | The inputs of the controller take 3.6 V without a supply. | The host can damage the controller when the panel is off. |
| A-08 | The track from J1 to C2 takes 600 mA during a short circuit. | The track can burn. No board exists, so this is open. |
