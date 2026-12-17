# Professional design checks

The [Copperline proposal](../specs/2026-12-17-copperline.md) includes simulation, board maker rules and optional checks for test pads. Separate approval to build a prototype from approval for production. These tests are recommendations, not universal requirements. Use the applicable part data, supplier process and approved project limits. Record the board revision, evidence and reviewer for each decision. Keep a check open if evidence is missing.

## Before the prototype build

- **Component stress.** [Panasonic requires power derating for ERJUP resistors](https://industrial.panasonic.com/cdbs/www-data/pdf/RDP0000/AOA0000C337.pdf) above 70 °C ambient. [NASA’s example margins](https://llis.nasa.gov/lesson/676) concern space equipment. Do not apply them by default. **Test:** Calculate the highest dissipation in R1 across supply and resistance tolerances. Reject a result below the nominal rating but above the applicable limit on the temperature curve.

- **Failure effects.** In [TI’s LMR51440 application circuit, Table 4-2](https://www.ti.com/document-viewer/lit/html/SFFS413/GUID-95B9419F-F317-427D-BA2F-3A00B464F9A6), a feedback short to ground can damage the load without damaging the regulator. **Test:** Trace that fault to each load in the schematic. Reject a review that checks only the regulator. Require evidence that protection keeps each load within its fault limits.

- **Assembly files.** [JLCPCB’s assembly FAQ (questions 2 and 10)](https://jlcpcb.com/help/article/pcb-assembly-faqs-part-2) describes differences in rotation conventions and how it resolves conflicting polarity marks. **Test:** Reverse D1 in a copy of the placement file. Reject the package if the assembly preview places the cathode opposite the approved drawing.

- **Design for test.** [Keysight](https://www.keysight.com/blogs/en/tech/educ/2024/in-circuit-test) describes probe access and alternative tests for inaccessible nodes. **Test:** Block the only probe path to a connector net in the fixture model. Mark an open joint as untested unless another documented test can detect it.

## Before production

**Physical validation.** [TI’s PMP23420 report (sections 2.2, 3.3 and 3.4)](https://www.ti.com/lit/ug/tidt384/tidt384.pdf) records thermal images, load steps and startup waveforms. **Test:** Measure startup and load response on the assembled prototype. Record temperatures at thermal equilibrium. Accept only if measurements meet project limits at each specified input, load and ambient condition. A simulation alone does not pass this test.

## Example: a 24 V to 5 V supply rated for 2 A

These are proposed acceptance tests, not limits for a real board.

1. **Identify the requirement.** Give the 2 A load requirement an ID and cite the design brief. Ask whether 2 A is continuous or a peak. Record the operating range, permitted voltage drop and ambient temperature. Do not assume that 24 V is the maximum input. [NASA's verification matrix](https://www.nasa.gov/reference/appendix-d-requirements-verification-matrix/) links each requirement to an identifier, source and verification method.
2. **Define what the models can prove.** For example, test a load step in ngspice and a startup sequence in OpenModelica. Link both tests to the same design revision. If a model omits current limiting, report overload protection as unverified. A successful run does not establish hardware performance. See [Analog Devices MT-099, page 1](https://www.analog.com/media/en/training-seminars/tutorials/MT-099.pdf).
3. **Separate defaults from limits.** Suppose the approved minimum width is 0.50 mm and the routing default is 0.60 mm. Test a 0.55 mm segment and a 0.40 mm segment on that net. With no other constraints, only the latter must fail. [KiCad 10 net classes](https://docs.kicad.org/10.0/en/pcbnew/pcbnew.html#board-setup-net-classes) set default track widths and via sizes. Use a custom rule for the net-specific minimum.
4. **Preserve placement intent.** Link the input capacitor to the regulator's VIN pin, not just its net. Review the feedback path relative to the inductor. If the source says “close” without a distance, request review rather than inventing a limit. See [TI AN-1149, sections 2–5](https://www.ti.com/lit/pdf/snva021).
5. **Challenge the handoff.** Change the copper thickness after approval. Mark affected width calculations and PCB checks stale. Keep unrelated evidence. Block release until the affected checks and approvals are current.

## Candidate schematic input: tscircuit

The [tscircuit build guide](https://github.com/tscircuit/docs/blob/main/docs/guides/running-tscircuit/programmatically-building-circuits.md) shows how to turn React circuit descriptions into [Circuit JSON](https://github.com/tscircuit/circuit-json). That format can contain both logical components and PCB geometry. Accepting the language is a different decision from using the layout helpers in the current proposal.

**Recommendation:** Try TSX for parts and connections before designing a new language. Keep requirements, limits and test cases separate. Reference each circuit element by a stable project identifier. Do not maintain a second hand-written netlist.

- Run the pinned TSX toolchain outside the C11 engine. Treat agent-generated TSX as executable code. Isolate it from credentials, the network and project writes. Accept prebuilt Circuit JSON for offline checks.
- Import only a documented subset of Circuit JSON. Reject unresolved pins, unsupported electrical constructs and ambiguous connections. Ignore PCB geometry during schematic generation.
- Compare the resulting KiCad netlist with the approved connections by part and pin, not by drawing coordinates. Flag electrical edits made in KiCad before regenerating the design.

**Trial:** Use a regulator, two instances of the same input block and a multi-unit component. Change one connection in the second instance. Require the importer to preserve both identities and report only the intended connection change. Reject an unmapped pin. Repeat with the same inputs offline and compare the normalized netlists.
