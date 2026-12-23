# Reference circuit fixtures

Synthetic files for `installed_reference_parts`. The circuit, its source and its review are not real. Do not use them in a design.

| File | Content |
| --- | --- |
| `buffered-divider.json` | A resistor divider with one half of a dual amplifier. It has a part with three units. |
| `one-divider.json` | One instance. 10 V and two resistors of 10 kohm give exactly 5 V and 0.5 mA. |

The test copies the part records `dual-amplifier.json` and `resistor.json` from [`fixtures/part-evidence/records`](../part-evidence/records) into the same directory.
