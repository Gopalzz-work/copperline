# Example panel

A small operator panel with 30 parts on 6 sheets. It shows the complete schematic workflow of Copperline from a brief to a package that a person can review.

**Everything here is synthetic.** The company "Copperline Test Parts", its part numbers, ratings, stock and "Synthetic reviewer" do not exist. A review in a file of this directory shows the format only. It is not the approval of a person. You cannot buy or make this panel.

The design was made for this repository and has its license, GPL-3.0-or-later. It uses symbols and footprints of the KiCad libraries, and Copperline draws the symbols of U1 and U2.

## Make the package

You need Copperline, CMake 3.22 or newer, KiCad 10.0.9 with its libraries, ngspice and OpenModelica. No step uses a network.

```sh
cmake -DCLI=<copperline> -DOUTPUT=<new-directory> -P fixtures/panel/package.cmake
```

This takes approximately one minute. The package is in `<new-directory>/handoff`. Open its `HANDOFF.html` first. The project, each input and each result are in `<new-directory>/source`.

| Option | Use |
| --- | --- |
| `-DPROJECT=<directory>` | Make the package from a KiCad project of this example that a person changed |
| `-DSTOCK=<file>` | Use another stock response |
| `-DAS_OF=<time>` | Examine the age of the stock response at another time. The default is one hour after the synthetic response. |

The script ends with an error if the package is not complete. With `-DPROJECT`, the schematic must agree with the circuit in this directory, and its net classes, their nets, its board limits and its custom rules must be the calculated ones ([`same-rules.cmake`](same-rules.cmake)). The rules are calculated again for the changed sheets. So a person can add a text or move a part. A changed value, connection, or name of a sheet or a net makes the package incomplete. It never approves a package. A person does that: see [the review of a package](../../docs/package.md#review-a-package).

## Files

| File | Content |
| --- | --- |
| `brief.md` | What the panel must do. Each requirement names its part of the brief. |
| `requirements.json` | The limits, the operating cases and the method of each check |
| `assumptions.md` | What nobody proved |
| `panel.circuit.json`, `panel.plan.json` | The circuit, and the parts, sheets and names of the schematic |
| `parts/` | One evidence record for each part |
| `panel.rails.json`, `panel.stress.json` | The models of the supplies, the signals, the losses and the faults |
| `panel.constraints.json`, `process.profile.json` | The rules for a later board, and the limits of a synthetic manufacturer |
| `panel.bench.json`, `models/amplifier.lib` | The circuit simulation with ngspice |
| `panel.scenario.json`, `models/PanelRails.mo` | The start of the supplies with OpenModelica |
| `stock-request.json`, `stock-response.json` | The stock check for 10 panels |
| `panel.review-facts.json` | What KiCad does not know about the connector |
| `bench-procedure.md` | The proposed measurements for a board that does not exist |

## Calculations by hand

These values come from the formulas and not from Copperline, so a person can compare the reports with them.

| Value | Calculation | Result |
| --- | --- | --- |
| Logic rail | 0.77 V x (1 + 33 kohm / 10 kohm) | 3.311 V |
| Logic rail, lowest | 0.765 V x (1 + 32.67 kohm / 10.1 kohm) | 3.24 V |
| Logic rail, highest | 0.775 V x (1 + 33.33 kohm / 9.9 kohm) | 3.38 V |
| Loss of U1 | (5.25 V - 3.15 V) x 84.6 mA + 5.25 V x 5 mA | 0.204 W |
| Junction of U1 | 60 degC + 0.204 W x 180 K/W | 96.7 degC |
| Monitor A | 5.0 V / 2 | 2.5 V |
| Monitor B | 3.3 V / 2 | 1.65 V |
| Filter of a monitor | 1 / (2 x pi x 5 kohm x 100 nF) | 318 Hz |
| Start of the logic rail, from 4.5 V on V5 to 3.0 V on V3V3 | 0.72 ms + 1.5 ms x 3.0 V / 3.311 V - 0.9 ms | 1.18 ms |

The rail model uses 3.2 V to 3.4 V at 25 degC and 3.15 V to 3.45 V in the worst case. Both ranges are wider than the divider needs.
