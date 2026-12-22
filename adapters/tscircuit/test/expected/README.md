# Expected results

A person writes `dual-follower.json` from the circuit description in `docs/circuit-json.md` and the LM2904 pin table. The adapter and tscircuit do not write it. Do not update it from adapter output: a difference is a finding.

Each pin entry is `[net, hint]`. The hint must be one of the port hints of the builder. Values are in ohms.
