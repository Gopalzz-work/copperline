# Disposable trial: schematic feasibility

Question: can a small circuit description survive TSX → Circuit JSON → C11 → editable KiCad without losing pin identity? This branch is a local experiment, not production code. No reference project files or vendor part data are inputs.

1. Define a synthetic panel with a 24 V input, a 5 V converter module, two active-low switch channels, a controller, a stepper driver, connectors and probes. Use abstract blocks, not real part ratings.
2. Exercise the C11 importer with one explicit named net per port. Compare the pin graph to an independent list. Reject duplicate or missing connections. If tscircuit is unavailable, use a labelled synthetic source-record fixture and keep the TSX verdict open.
3. Render an editable KiCad 10 sheet with the prototype layout adapter. Verify the exported KiCad XML netlist against the expected pin groups. Inspect the PDF and report ERC separately. Never interpret these as manufacturing approval.
4. Try a one-field change after a manual annotation. Preserve unrelated bytes and reject conflicting values. Record timings separately for import and the complete tool run. Do not extrapolate to the eight-sheet benchmark.
