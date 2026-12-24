# Bench procedure of the example panel

Revision A. This is a proposal. No board exists, and nobody did this procedure. It does not permit a person to make a board.

## Equipment

- A supply with an adjustable voltage from 0 V to 6 V and a current limit
- A multimeter with an error of less than 0.1 %
- An oscilloscope with two channels
- A thermal camera or a thermocouple
- A load of 150 mA for 3.3 V

## Before the first supply

1. Look at the board. Q1, D1, D2 and D3 have the correct direction.
2. Measure the resistance from TP1 to TP3 and from TP2 to TP3. Each value is more than 1 kohm.

## Measurements

Set the current limit to 100 mA for steps 1 to 3. Connect the negative lead to TP3.

| Step | Method | Do this | Point | Limit |
| ---: | --- | --- | --- | --- |
| 1 | - | Increase the supply slowly to 5.0 V. Stop if the current is more than 60 mA. | TP1 | 4.9 V to 5.0 V |
| 2 | `bench:monitor-a` | Measure. | TP4 | 2.45 V to 2.55 V |
| 3 | `bench:monitor-b` | Measure. | TP5 | 1.6 V to 1.7 V |
| 4 | `bench:rail-voltage` | Set the current limit to 500 mA. Measure without the load and with the load on TP2. Do this at 4.75 V and at 5.25 V. | TP2 | 3.135 V to 3.465 V |
| 5 | `bench:start` | Switch the supply on. Measure from TP1 at 4.5 V to TP2 at 3.0 V. | TP1, TP2 | 0 ms to 5 ms |
| 6 | `bench:regulator-temperature` | Operate with the load for 30 minutes at 5.25 V. Calculate the junction for 60 degC. | U1 | 115 degC or less |

## Faults

Use a board that you do not need after the tests. Do the first test only after all steps above gave good values. The other two need the equipment of a test laboratory.

| Method | Do this | Point | Limit |
| --- | --- | --- | --- |
| `bench:reversed-adapter` | Set the current limit to 100 mA. Connect 5.25 V with the wrong polarity to J1. | TP1 | -0.3 V or more |
| `bench:surge` | Put a surge of 48 V with 2 ohm on J1.1. Measure with an oscilloscope. | TP1 | 12 V or less |
| `bench:discharge` | Put a contact discharge of 8 kV on J1.3. Then do step 1 to step 5 again. | J1.3 | Each value is inside its limit |

Write each value, the date, the name of the person and the serial number of the board. If a value is outside its limit, stop, and correct the design.
