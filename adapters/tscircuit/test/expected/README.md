# Expected results

An AI agent wrote `dual-follower.json` from the circuit description in `docs/circuit-json.md` and the LM2904 pin table. It wrote the file independently of the adapter. **No person has reviewed it yet.** A person must compare it with these two sources. Do not update it from adapter output: a difference is a finding.

Each pin entry is `[net, hint]`. The hint must be one of the port hints of the builder. Values are in ohms.
