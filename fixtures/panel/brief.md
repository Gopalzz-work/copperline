# Brief of the example panel

A small operator panel for a machine. A person turns a knob and sees a lamp. A host sends commands. The design is synthetic: no part and no company in it exists.

## logic-rail

The panel gets 5 V from an adapter. The logic rail is 3.3 V within 5 percent.

## start

The logic rail starts not later than 5 ms after the 5 V rail.

## monitors

The controller measures both supplies. Monitor A gives half of the 5 V rail. Monitor B gives half of the 3.3 V rail. Each monitor removes noise above approximately 320 Hz.

## temperature

The panel operates from -20 degC to 60 degC. The junction of the regulator stays 10 K below its limit of 125 degC.

## faults

A reversed adapter does not damage a part. The regulator takes -0.3 V at its input. A surge on the connector does not damage a part. The regulator takes 12 V at its input. A discharge on the connector does not damage a part. The controller takes -0.5 V at its input.

## supply

The stock data of each part is not older than two hours, and it shows sufficient stock for 10 panels.
