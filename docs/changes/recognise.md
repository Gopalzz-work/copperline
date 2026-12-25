# Circuit recognition

## Added

- Added the recognition of common circuits on a KiCad board: converters, gate drivers, sense resistors, thermal pads, crystals, memory lanes, pairs, clocks, resets, protection parts, isolation parts and decoupling. It gives the evidence of each match. A match is certain only if each condition of a list for its kind has a proof, and only certain matches propose layout obligations, all unconfirmed. It needs no schematic and no stated limit. No command uses it yet. [Issue #57](https://github.com/Gopalzz-work/copperline/issues/57).
- Added `.github/checks/board-recognition.sh`, which counts the matches on the KiCad demonstration boards and compares them with a list.

## Documents

| Question | Read |
| --- | --- |
| Which circuits does Copperline find on a board, and what does it propose? | [Recognition of circuits](../circuit-recognition.md) |
| When is a match certain? | [Conditions](../circuit-recognition.md#when-a-match-is-certain) |
| What does it not find? | [Known limits](../circuit-recognition.md#known-limits) |
| How are false matches tracked? | [False matches](../circuit-recognition.md#false-matches) |
| Which objects does an obligation name? | [Objects of the obligations](../circuit-recognition.md#objects-of-the-obligations) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/recognise.md) |

## Manual C review

Reviewed files: `recognise*.c` and their headers. The tests and fixtures are not part of the review.

| Subject | Review result |
| --- | --- |
| Memory | No allocation. The caller has the result, about 30 MB, as a static object. Each array has a fixed size in `recognise.h`. A full array gives `limit_exceeded`, and the caller must not save the obligations. |
| Recursion and loops | No recursion, `goto` or function pointers. Each loop visits the pads of a part, the pads of a net, the parts, or the entries of a table with a fixed size. A search in a hash table stops after one pass. |
| Integer safety | Record numbers and counts use `uint32_t` and are checked against the size of the array. Areas and sums of coordinates use `uint64_t`, `int64_t` or `double`. The hashes use unsigned arithmetic, which wraps by definition. |
| Order | The merge sort of the parts and nets uses two tables of a fixed size and no recursion. Its comparison has no equal records: equal names are in the order of their record numbers. |
| Text from the board | Names go into buffers of a fixed size. A longer name is cut. The value of a part keeps a hash of the whole value then, so another long value changes the text. The rules compare parts and nets by their record numbers, not by a cut name. The names are data: they are never a format string, a path or a command. |
| Format strings | Each text comes from a constant in the source. Only `$1`, `$2` and `$3` in these constants are replaced. |
| Analyzer exceptions | `bugprone-easily-swappable-parameters` has `NOLINTNEXTLINE` comments directly above static or internal functions with adjacent record numbers, such as a part and a net. All are `uint32_t` in the board index. The tests compare the resulting objects, which a wrong order changes. |
| Hash collisions | An identity has 64 bits and is not cryptographic. A person who edits a board on purpose could make two equal values. The identity finds accidental changes only. |
| Incomplete results | Each match starts as `possible` and proposes nothing. Only one function, in `recognise_proof.c`, makes it certain, and it needs each condition of a list. The rules record each object before this, and an obligation can take only these recorded objects. The result counts parts and pins that the rules could not read, so an empty list never means that a board has no such circuit. |

- **Tests:** `copperline-recognise-tests` with the address and undefined-behaviour sanitizers; circuits, look-alikes, limits, ten equal runs and texts with special characters; `copperline-recognise-property-tests` with changed transistor, diode, driver and power path circuits, and capacitors to several grounds; a limit for the steps of the rules on large boards; `board-recognition.sh` for the KiCad demonstration boards.
- **Risk:** the rules read names that people wrote. Unknown names give missed circuits, and an engineer must confirm each obligation. No engineer has examined the matches on the demonstration boards.
