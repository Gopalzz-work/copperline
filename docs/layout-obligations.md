# Layout obligations

A layout obligation is one measurable statement about the finished board, for example "the pad of C12 is at most 2 mm from pin 7 of U3". It has a limit, the source of that limit and a checker. This page describes the engine part in `engine/src/layout_obligation*.c` and `layout_profile.c`, and the [command](#command) that reports the obligations.

| Question | Section |
| --- | --- |
| What does a result mean? | [States](#states) |
| Which limit applies? | [Limits](#limits) |
| What can an agent change? | [Who decides](#who-decides) |
| When does a release pass? | [Release](#release) |
| Where is the data? | [Project files](#project-files) |
| How do I confirm the starter limits? | [Layout profile](#layout-profile) |
| How do I get the results? | [Command](#command) |

## States

| State | Meaning |
| --- | --- |
| `pass` | A complete, current measurement meets the limit, also with its stated error. For some rules, it is also a complete search that found nothing on this board that can violate the rule (`none_found`), such as a trace without a layer change. |
| `fail` | The value is outside the limit, KiCad reports a violation, or what the rule needs is `absent`, such as a ground via. |
| `not_checked` | There is no answer. `reason` says why. |
| `not_applicable` | The rule is wrong for this circuit with each layout, and the checker gives a note. A mandatory obligation still blocks until an engineer removes it. |
| `waived` | An engineer accepted this result for this board. `without_waiver` keeps the original state. |

These cases never give `pass`:

- No limit has a source (`no_limit`), or the minimum of one source is above the maximum of another (`limit_conflict`).
- The checker needs a value that nobody gave, such as the current (`no_input`).
- The measurement is for another board (`other_board`) or for other objects or inputs (`other_basis`).
- The checker compared nothing (`nothing_examined`) or skipped something (`incomplete`).
- Nobody said that KiCad filled the zones of this board, and the rule depends on the fills (`old_fills`). The reply then has only an `estimate`.
- The value is an estimate (`estimate_only`), is outside the model (`outside_model`), or is too near to the limit for its error (`undecided`).

KiCad and the native checks stay apart. A KiCad violation always fails, except if an object of the obligation is not on the board (`object_missing`): then the state is `not_checked`. A clean KiCad check does not repair a native failure. It belongs to one exact board and one exact limit, so it ends with each edit. The hash of the board also covers the KiCad project settings, the custom rules, the KiCad build and each other file that a checker reads (`cp_obl_board_hash`), because they change what KiCad measures.

## Limits

Copperline never invents a limit. Without a number from a source, the obligation stays `not_checked` and the reply has a `question`.

The first source with a number wins: data sheet, handoff, calculation, layout profile. This applies to the minimum and the maximum separately, so a maximum from the handoff also counts when the data sheet gives only a minimum. Limits of the same kind of source must all be met. The reply lists all sources with `used`, also a source of the profile that has only a `statement` and no number, and `sources_disagree` shows a difference. When the profile decides, `choice_reason` says why it chose this view.

A limit that was calculated for one stackup ends when the stackup changes (`limit_outdated`).

A minimum distance can be a multiple of the height above the reference plane, with the unit `plane_height`. The reply gives it in millimetres.

### A rule that cannot fit

`fit` compares the limit with the board. On a two-layer board of 50 mm by 40 mm with a plane height of 1.53 mm, 20 heights are 30.6 mm from each edge. That needs a board of 61.2 mm. The reply says so and suggests a plane at most 1 mm away, for example with four layers. With the plane distance of the profile, 0.25 mm, the rule needs 5 mm from each edge. `possible` means only that the outline does not exclude the rule.

## Who decides

| Action | Agent | Engineer |
| --- | --- | --- |
| Add an obligation, a limit or an input with a source | Yes, the result stays advisory | Accepts it |
| Dispute an obligation with a reason | Yes, it stays in force | Decides |
| Remove an optional obligation | Yes | Yes |
| Remove a mandatory obligation | No | Yes |
| Waive a result, accept a limit, adopt a profile | No | Yes |

A decision of an engineer needs a proof from the approvals (`CpOblAuthority`). Until the approvals are connected, no such decision has an effect. A decision in a file is only a claim. Each change of an obligation, its limits or its inputs ends the proof. A waiver covers one board revision with its project settings, one layout profile, and the range of values that the engineer accepted. For something that is absent, such as a missing ground via, the waiver must say so (`accepts_absent`). A waiver never covers a KiCad violation, or a failure of a check that skipped something. A waiver of a value does not cover a missing KiCad proof, but a waiver of a missing check does.

### When the design changes

The recognition of circuits and the import of the handoff run again after each change of the design, as one complete round (`cp_obl_derive_begin` to `cp_obl_derived`). An equal obligation changes nothing. If a limit or an input is different, the new one replaces the old one, and an engineer must accept it again. A limit or an input that the round does not give any more has no effect. An obligation that the round does not give any more stays, but it is `withdrawn` and an engineer must decide about it again.

Each object has an `identity`: a hash of its value, library identifier, footprint, part number, the nets of its pins and if it is fitted. For a net, it covers the pins and parts that the net connects. For a rule area, it covers the outline, the layers and the keepout settings. If another part takes the same place, all earlier decisions about the obligation end, also for an obligation that only an agent gave. This also brings back an obligation that an engineer removed for the old part. If the identity is not known, nobody can accept the obligation (`object_unknown`), and a mandatory one blocks a release. A new reference, such as C15 for C12, changes the label of the object only when the engine or the handoff gives the obligation again.

An engineer decides for one design. A current, a limit or the reason of a removal can depend on parts that the obligation does not name. Thus each change of the design ends the acceptances, the removals and the waivers, and the engineer must decide again. An adopted profile stays adopted. Call `cp_obl_verify` after each round: the authority then proves the decisions again if the design is the same.

An agent can take back a wrong limit of the design with `cp_obl_withdraw_limit`. The file keeps it with `withdrawn`, so that the next round does not bring it back and the engineer sees it.

An agent cannot hide an obligation of the design. The text of the design replaces the text of the agent, and its values stay beside those of the agent.

Some rules only have a meaning together, such as the copper width and the current density. The definitions in `layout_obligation.h` say which ones. If one of them has no limit from a source, such as the trace length of a crystal, it stays `not_checked` with a question.

A requirement that no checker can measure has the rule `general.person_check`. Each statement is a separate obligation. It stays `not_checked` until an engineer waives the missing check. The waiver accepts the open risk. It is no evidence that somebody did a bench test.

## Objects and roles

The objects of an obligation have roles. The circuit recognition and the checkers use them in the same way. If a role is necessary for a rule (`roles` in `cp_obl_rule`), an obligation without it is refused (`missing_role`).

| Rules | `subject` | Other roles |
| --- | --- | --- |
| `decoupling.*` | The capacitor pad on the supply. For `value_ratio` and `value_order`, all capacitors. For `value_order`, each one has its `rank` in the order of the data sheet, from 1 for the nearest | `serves`: the supply pin. `reference`: the ground net |
| `switching.loop_*`, `switching.node_area` | All pins in the loop, or the net of the switch node | `reference`: the ground net |
| `switching.feedback_distance` | The feedback net | `away_from`: the net of the switch node and the inductor |
| `oscillator.*` | The crystal, its capacitors and its nets | `serves`: the pins of the chip, and the output net of an oscillator module. `reference`: the ground net |
| `matching.*`, `pair.*`, `impedance.*` | All nets of the group or the pair. If a pair has more than two nets, each one has its line as `rank`, 1 or 2 | `serves`: pins that limit the measured part. `reference`: the net of the plane |
| `return.*`, `critical.*` | The net. None for a rule for the full board | `reference`: the ground net. For `return.ground_splits`, each ground net that is not isolated. For `critical.guard_ring_gaps`, the net of the ring |
| `current.*` | The net | `serves`: the source and the load pins |
| `heat.*` | The hot part | `away_from`: the sensitive parts. `reference`: the net of the thermal pad |
| `protection.*` | The protection part. For `filter_coupling`, the pins of the input side | `serves`: the pin of the connector, or for `filter_coupling` the pins of the output side. `away_from`: the circuit. `reference`: the ground net |
| `isolation.*` | Each part across the barrier | `reference`: two nets, one for each side: its ground or supply net, or without one the net with the most pads |
| `sense.*` | The two pads of the sense resistor | `serves`: the two pins that measure |
| `mechanics.*` | The part. For `mechanics.polarity`, each part with a polarity. None for a rule for the full board | |
| `general.*` | The net or the part | `away_from`: the object at the other end of the distance |

## Release

`cp_obl_release_begin`, `_add` and `_end` collect the results. `approvable` means only that these checks do not block an approval. `blocked_by` lists the reasons with their counts, and `first` names the first obligation:

- a mandatory obligation that failed, was not checked or has no result
- a missing KiCad proof
- a profile that is absent, not adopted, or has unconfirmed limits
- a limit or input that no engineer accepted
- a mandatory obligation about an object that the current design does not identify (`object_unknown`)
- obligations that were not derived from the current design
- a decision without its proof, or a signed decision that is absent from the file

A change of the set between the begin and the end makes all results old, so the release is then blocked.

With an unadopted profile the checks still run. Their results are `advisory` and the approval is blocked.

## Project files

Both files are beside the board. `<board>` is the name of the board without `.kicad_pcb`, so `demo.kicad_pcb` has `demo.obligations.jsonl`. KiCad does not read them, and the board file gets no Copperline data.

| File | Content | Schema |
| --- | --- | --- |
| `<board>.obligations.jsonl` | One JSON object in each line: a header, the obligations, the decisions | `copperline.layout-obligations.v1` |
| `<board>.layout-profile.json` | The default limits | `copperline.layout-profile.v1` |

Objects have the UUID that KiCad gives them. A net has its name, because KiCad gives it no UUID. A symbol has its complete path, because a sheet that is used two times has the same symbol UUIDs.

The file has no states and no measured values, so an old `pass` cannot come from a file. An unknown member, a repeated member, a wrong unit, and marks that contradict each other (`invalid_marks`), such as a withdrawn limit in an obligation without the mark `withdrawn`, are errors, and the complete file is then refused. The names and the paths of one obligation have at most 65,536 bytes, so that its line always loads again. IDs such as `OB-014` are never used again. A gap in the IDs blocks a release. Two obligations whose names were made to have the same internal key are refused (`key_collision`). Rename one of the nets, because a removal does not free the key. If somebody deletes the last obligation and also changes `next`, the file alone does not show it. The recognition adds an obligation of the design again. The approvals find an obligation that an engineer accepted. This includes an acceptance for an earlier design: it has no effect any more, but it must stay in the file until an engineer decides again. An obligation that only an agent added can be lost or made optional by an edit of the file, so keep the file in version control.

Numbers have at most six decimals in the base unit and are stored exactly. A number that would need rounding is refused.

## Layout profile

[`profiles/layout-starter.json`](../profiles/layout-starter.json) has the starter limits of the [Phase 2 specification](specs/2026-12-22-phase-2-pcb.md#starter-layout-profile). Each rule has one to four views. Each view names its source, and exactly one is `chosen`. A rule with more than one view gives the reason. A source without a number gives no limit, so the rule asks.

**The starter limits are not confirmed.** They were read from converted text. A person must compare each one with the printed book before the profile is released. Then add this member to the view:

```json
"confirmed": {"by": "Name", "on": "2026-12-23"}
```

Some views do not have the exact place in the book, because the specification does not record it. Correct `source` and `locator` at the same time. A chosen limit without a confirmation blocks each approval (`profile_unconfirmed`). A changed profile needs a new `revision` and must be adopted again.

## Command

```text
copperline check obligations <board.kicad_pcb> [--obligation <ID>] [--from <N>] [--limit <N>]
```

The command reads the board, its obligations file and, if it exists, its layout profile. It writes one JSON document with the schema `copperline.board-obligations.v1`. It changes no file. An agent uses the tool [`check_obligations`](mcp-server.md#board-tools).

| Member | Content |
| --- | --- |
| `ok` | `true` only if at least one obligation passed or is waived, none failed and none is without a result. It is not an approval |
| `complete` | `false` if an obligation has no result |
| `counts` | The number of obligations with each state. A pass is only counted |
| `unmeasured` | The number of obligations without a result for which this version has no checker, and what an agent can do. It is absent if there is none |
| `findings` | One page: first `failed`, then `not_checked`, `not_applicable` and `waived`. `next` is the number for `--from`, or `null` |

These members of a finding and of `profile` often need an explanation:

| Member | Meaning |
| --- | --- |
| `reason`: `no_measurement` | This version has no checker for the rule. No input, limit or profile changes that. The obligation stays open. An obligation with another reason, such as `no_limit`, can get this reason after its limit is known: `unmeasured` counts both |
| `mandatory` | The board cannot be approved before the obligation passes, is waived or is removed. This is not always sufficient: see [Release](#release) |
| `advisory` | No engineer approved the limit for this design yet. A limit of the profile needs an adopted profile without unconfirmed limits. Another limit or an input needs an acceptance. A finding can be mandatory and advisory at the same time |
| `match` | Why the circuit needs the obligation |
| `object_unknown` | The design does not identify a part, pin or net of the obligation. Nobody can accept it |
| `unconfirmed_limits` | The number of chosen limits of the profile that nobody compared with their source. Above 0, an adoption is not enough |

`--obligation` gives all facts about one obligation, also if it passed. A finding that does not fit on a page has the member `cut` and only its main facts.

| Exit code | Meaning |
| --- | --- |
| 0 | `ok` is `true` |
| 2 | Wrong arguments, or a file that has an error |
| 3 | An obligation failed or has no result |

**No checker measures an obligation in this version**, so each result is `not_checked`, or `not_applicable`. The checkers of copper, current and circuits connect to `CpOblMeasure` in `engine/src/obligation_check.h`.
