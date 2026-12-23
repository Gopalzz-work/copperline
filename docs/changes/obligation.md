# Layout obligations

## Added

- Added layout obligations: one measurable statement for each layout rule, with its limit, the source of the limit and the KiCad UUIDs that it is about. A result is `pass`, `fail`, `not_checked`, `not_applicable` or `waived`. Without a limit from a source, the result stays `not_checked` with a question. No command uses this part yet. [Issue #56](https://github.com/Gopalzz-work/copperline/issues/56).
- An agent can add or dispute an obligation. Only an engineer can remove a mandatory one, accept a limit, waive a result or adopt a layout profile. Until the approvals of [issue #25](https://github.com/Gopalzz-work/copperline/issues/25) are connected, no such decision has an effect.
- Added the starter profile `profiles/layout-starter.json` with its sources. All its limits are unconfirmed, so it cannot support an approval. A person must compare each limit with the printed book or original PDF first.
- Added the project files `<board>.obligations.jsonl` and `<board>.layout-profile.json`, which stay apart from the KiCad files.
- Added the fuzz mode `obligation`.

## Manual C review

Reviewed files: `layout_obligation*.c`, `layout_profile.c` and their headers. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Function pointers (rule 9) | Exception: `CpOblAuthority` has two function pointers with a context. **Reason:** the approvals of #25 give the proof of an engineer, and the obligations must not depend on them. A test can also give a different authority. **Bounds:** two functions call them, and nothing stores them. A null authority, or a null pointer in it, proves nothing. **Risk:** a caller that gives its own authority can confirm each decision, so the caller is part of the trusted code. **Tests:** decisions with no authority, one that refuses, and one that signs only what it saw. |
| Dynamic memory (rule 3) | None. The caller gives all storage. `CpOblSet` has about 65 MB, so that it can hold a large board, and must be static. No function has such an object on its stack or copies it. |
| Recursion and loops (rules 1 and 2) | No recursion. Each loop stops at a count that a constant limits. The search in the hash tables stops after the number of slots. |
| Function size (rule 4) | No function has more than 60 lines. |
| Integer safety | Values are 64-bit integers in millionths of the base unit. A number with more than six decimals, or outside the range, is refused. The calculation of a limit from the plane height checks for overflow first. |
| Pointers and strings | The set copies all names into its own storage and stores positions, so it has no pointer into the input. A profile points into the text of the caller, and the header says so. |
| Untrusted files | A file with one error gives an empty set. A decision of a file is only a claim until the authority proves it. |
| Hashes | The hashes have 64 bits and find mistakes, not attacks. The signed record of an approval must have its own cryptographic hash. |
| Similar parameters | Some functions have adjacent parameters of one type, with a `NOLINTNEXTLINE` comment. The names say what each value is, and a structure for two values would not make the calls clearer. |
| Assertions (rule 5) | The files have no `assert`. The desktop exception applies: a wrong argument gives an error result. |
| Evidence | `unit_layout_obligation`, the fuzz mode `obligation`, `engine-static.sh`, and the test with the address and undefined behaviour sanitizers. |

## Documents

| Question | Read |
| --- | --- |
| What is a layout obligation, and who decides about it? | [Layout obligations](../layout-obligations.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/obligation.md) |
