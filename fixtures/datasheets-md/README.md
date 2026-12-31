# Synthetic datasheets.md responses

Copperline wrote these files for its tests. The parts do not exist, and no file contains data from datasheets.md or from a manufacturer.
The files use the public response format, so a test can replay them without a network. The license of Copperline applies.

- `regulator-*`: agrees with `fixtures/part-evidence/records/regulator.json`.
- `amplifier-*`: has typical values, limits that are not numbers, warnings and a text that looks like an instruction.
- `denied-*`: an authorization denial.

Do not add a real response here. See `docs/datasheets-md.md`.
