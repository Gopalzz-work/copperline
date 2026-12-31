# Preview and apply a change

`copperline eval` changes a KiCad project in two steps. The first step makes a preview: a complete project that KiCad can open, a report, and a digest. The project does not change. The second step applies exactly this preview, and only if the project, the preview, its report and KiCad are still the same. It does not read the baseline and the proposal again: the preview has the result of them.

```sh
copperline eval <project> --edit-sheet <sheet-file> --edit-ref <REF> (--edit-value <VALUE> | --fitted yes|no)
copperline eval <project> --baseline <project> --proposed <project> --scope all|<file>[:<REF>] ... [--keep <id>] ... [--take <id>] ...
copperline eval <project> --apply <digest>
```

Each preview command also accepts `--preview <new-directory>`. `--apply` then needs the same option.

**An applied change is a draft.** It is not an approval, and it carries no earlier approval over (`approvals_carried_over` is always `false`). The digest does not show who confirmed the preview.

## Change one part

1. Run the first form with the sheet file, the reference and the new value.
2. Read `summary`. Look at `design_changes.items` and `findings`.
3. Run the command in `next`.

A sheet file can be on more than one place. It has one value for all its places, so the change is in each of them, and the report lists each one. The rules for the target are those of the [lossless edit](roundtrip-cli.md#command).

## Put a new design into an edited project

Use this after a person worked in the project, and you made a new design from the changed plan. Keep the last accepted design: it is the baseline.

1. Generate the new design in a new directory with [`generate schematic`](schematic-generation.md).
2. Run the second form. `--scope` names each file that the new design can change, for example `--scope power.kicad_sch`.
3. If the state is `needs_reconciliation`, read each item with `"result": "needs_decision"`, and each item in `changed_connections`, `other_changes` and `net_class_changes`. Decide it with a person.
4. Run the command in `next`. It has `--keep` for each open item. Replace `--keep` with `--take` where the new design is correct.
5. If the state is `ready_for_confirmation` or `needs_review`, read the report and look at the staged project in KiCad. Then run the command in `next`.
6. Keep the new design as the baseline of the next change. State the decisions of the person in the plan if `plan_member` has a name.

The position of each part, the wires, the notes, the fields and the references of the person stay. Only the statements that the new design changes get new bytes.

## States

| `state` | Exit | Meaning |
| --- | ---: | --- |
| `ready_for_confirmation` | 0 | The preview can be applied. |
| `needs_review` | 3 | The same, but the rules check of KiCad has a new finding or other settings, or a finding needs a look in KiCad ([when](#design-changes-and-findings)). The digest covers the report that shows it, so the apply with this digest is the statement that you saw it. |
| `needs_reconciliation` | 3 | An item needs a decision. The preview cannot be applied. |
| `blocked` | 3 | The result is not correct. `blocked_by` has the reason. The preview cannot be applied. |
| `no_change` | 0 | The project already has the requested state. There is no preview directory. |
| `applied` | 0 | The project has the files of the preview. `undo` has the command for the checkpoint. |
| `incomplete` | 1 to 7 | The command was refused. `error` has the reason. The project did not change, except if the reason is `apply_not_verified`. |

`next` is the exact next command. It is `null` if a person must first correct the project or the proposal.

## Undo and recovery

Each apply keeps the old files in a checkpoint. `copperline tx <project>` lists the checkpoints and can put the old files back. If a computer stops during an apply, each later `eval` gives `transaction_pending`. Run `copperline tx <project>`, and follow its `next`.

## What the preview has

The default directory is `<project>.copperline-preview`, next to the project.

| File | Contents |
| --- | --- |
| `project/` | The complete project after the change. Open it in KiCad to look at it. Do not edit it. |
| `report.json` | The report without the parts that depend on the place: `next`, the directory and the digest |
| `preview.json` | The digest and what it covers. It is written last. |
| `README.txt` | The proof that Copperline made the directory |

A new preview replaces an earlier one only at the default place, and only if Copperline made it, nobody changed it, and no KiCad editor has it open. Each other existing directory, file or link gives `preview_exists` or `preview_in_use`, and it stays as it is. The directory cannot be in the project or in the libraries of an installed KiCad, also with `KICAD_SHARE` (`invalid_preview`). The baseline and the proposal cannot be in the directory of an earlier preview (`source_in_preview`, exit 2), because the new preview replaces it. The command removes nothing then.

The digest covers the bytes of all files of the project, of the baseline, of the proposal and of the staged project, the request with its scope and decisions, the report, the state, and the version, the commit and the libraries of KiCad. The files that only the KiCad window uses are not in it: `*.kicad_prl`, `*.lck`, `fp-info-cache` and `<project>-backups/*.zip`. A sheet in a directory with a similar name, for example `old-backups/`, is in it. A sheet with such a name is refused (`unsupported_sheet_name`).

## What can be refused at the apply

| Reason | Exit | Cause |
| --- | ---: | --- |
| `digest_mismatch` | 4 | The digest is not that of the preview at this place. |
| `stale_preview` | 4 | A file of the project changed after the preview. |
| `already_applied` | 4 | The project already has the files of the preview. |
| `preview_changed` | 4 | A file of the preview changed, or there is a link in it. |
| `toolchain_changed` | 4 | The selected KiCad or its libraries are different. |
| `other_preview` | 4 | The preview is for another project, or for an upgrade. |
| `preview_blocked` | 3 | The state of the preview does not permit an apply. |
| `transaction_pending` | 3 | An earlier change is not complete. It waits for its recovery, or it still runs. |
| `project_open` | 2 | There is a lock file of a KiCad editor. `open_file` names it. |
| `locked_file` | 2 | A file is read-only, or another program keeps it open. |
| `temporary_in_project` | 2 | `TMPDIR`, `TMP` or `TEMP` names a directory in the project. This also stops a preview, for each of the three projects. |

Close KiCad before the apply. KiCad keeps the earlier text in its window, and its next save would remove the change. A preview is possible while KiCad is open, but it has only the saved files.

## How three revisions become one

Copperline compares the baseline with the current project, and the baseline with the proposal.

- **Only the proposal changed a file:** The result has the file of the proposal.
- **Only the person changed a file:** The result has the file of the person, byte for byte.
- **Both changed a sheet:** Copperline merges the statements of the sheet by the UUID of their objects. The comparison is by meaning, so a new save by KiCad is not a change. The line ends of the person stay.
- **Both changed another file, or one side removed it:** The person decides about the complete file. The texts of this item are hashes.

The files that the generator makes from the plan follow the proposal and need no scope: `copperline-schematic.json`, `copperline-pins.json`, `copperline-generated.kicad_sym`, `copperline-toolchain.json` and `copperline-review/`. If the person edited one of them, the edit is lost, and `replaced_records` names the file. The checkpoint of the apply has the earlier file.

A change of the proposal outside `--scope` gives `outside_scope` with exit 4, and `outside_scope` lists each file or part. `<file>:<REF>` permits only the statements of this part in a sheet that all three projects have. It never permits a new file, a removed file or a file that is not a sheet. The part can have a different reference in each place of the sheet, and you can use each of them. If the reference is one part in the current project and another part in the proposal, it permits neither of them. Then name the file without a reference. All three projects must record the same KiCad (`toolchain_differs`). To change KiCad, upgrade the project first.

### Items

`items` has one entry for each changed statement, and the open ones are first.

| Member | Meaning |
| --- | --- |
| `id` | The name for `--keep` and `--take`. It is a hash of the object and its three texts, so a decision is never valid for other values. The same decision stays valid for the next change if these texts are the same. |
| `source` | `current` (only the person), `proposed` (only the proposal), `agreed` (the same change in both) or `conflict` (different changes) |
| `result` | What the result has: `current`, `proposed`, `same_in_both`, or `needs_decision`. An open item has the text of the person. |
| `baseline`, `current`, `proposed` | The text of the statement in each revision, or `null`. A long text has only the part around the first difference, with `...` at each place where it is cut. |
| `class` | For example `geometry`, `note`, `field`, `reference`, `value`, `fitted`, `wiring`. A design variant has the class `use`, or `field` if it has only fields without an electrical meaning. `attribute` has its name, for example `variant LowCost`. |
| `position_kept` | The proposal also moved the object. The position of the person stays. |
| `overruled` | `true` for a symbol definition that a symbol of the result needs. `result` is then not what `source` or your decision says. |
| `plan_member` | The member of the plan that can have the change of the person: `components.value`, `components.fitted`, `components.part`, `circuit` or `no_connects`. `null` means that the plan cannot state it. |
| `both_sources_preserved` | `true` if the plan cannot state the change. The person's text stays in the project, and the plan keeps its own. Each regeneration of this sheet needs the decision again. |

An item needs a decision if it is a conflict, or if the person changed something electrical: a value, a footprint, a part number, a fitted state, a use, a symbol or a sheet. Without a decision the plan and the project would say different things.

### Connections

The files do not show if a wire still has a connection. Therefore KiCad reads the baseline, the current project, the proposal and the result, and Copperline compares the nets. It uses the identity of each pin, so another reference or another net name is not a change. The identity of a part with more than one unit does not change if one side adds or removes a unit.

- If only one side changed connections, the result must have exactly the nets of this side.
- If both sides changed connections, the result must have both changes. Two pins that a side joined must be on one net, and two pins that a side separated must not be.
- If one side adds a pin to a net, or joins two nets, and the other side moves a pin away from this net, the moved pin follows the other side. The added pin stays with the rest of the net: the part that has the name of the net, or else the largest part, or else the part that is not on another net. Each side can also move another pin of one net to the same other net of the baseline. If the result is not clear, the state is `blocked`.
- If not, the state is `blocked`, with `merge_breaks_connections` or `connection_conflict`, also if other items are open. `connections.first_wrong_pins` names pins. A usual cause is that the person moved a block, and the proposal has a new wire at the earlier place. Correct the wires in KiCad, and make a new preview.

`changed_connections` lists what the person connected differently from the baseline. Each entry needs `--keep`. It does not accept `--take` (`invalid_decision`), because old wires cannot be put into a changed drawing. To remove such a change, correct it in KiCad.

`other_changes` lists the other electrical changes of the person that no single item shows. An example is a value `${RVAL}`: the person changed the variable in the project settings, and no sheet changed. Two equal statements can also give different values. Each entry has the same members and also the value of the `proposed` project and of the `result`, and it needs `--keep` too. If the proposal replaces the statement of such a value, `id` is that of the item of the proposal: `--keep` keeps the value of the person, and `--take` takes that of the proposal. If the part has more than one unit, there is one entry for each unit, and each one needs the same decision. Different decisions about one text are refused (`invalid_decision`), also for the units of a part with a conflict in a sheet. This also applies if the proposal removes the part or the field, and `proposed` and `result` are then `null`. To keep a removed part or sheet, `next` also keeps the removed wires of its sheet file, and the removed files and references of the sheet. If the settings are a conflict, the decision about this file is enough for these values. A decision about a statement is only about its text: if you take the settings of the proposal and keep a statement `${RVAL}` of the person, the part gets the value from the settings of the proposal. `design_changes` shows the value that the result really has. If the proposal starts to use a variable that the person changed, also in a new part, the state is `blocked` with each decision, because the result has neither the value of the baseline nor that of the proposal. Use the value in the proposal, or accept the settings of the person as the baseline first. This also applies to a new part with a text that KiCad calculates from the changed project, for example `${FILEPATH}`, `${REVISION}` or `${R1:VALUE}`: use the text itself in the proposal.

If one side adds a place of a sheet and the other side changes a part in this sheet, the new place has the changed part too, because both places use one file. This is not possible if the other side adds a part to this sheet (`duplicate_reference`, because the new part has no reference at the new place), changes a connection in it (`connection_conflict`) or gives a text that is different at each place, for example `${SHEETNAME}` (`unexpected_change`). Then make the proposal again from the current project, and use the current project as the baseline.

Only a decision about a part, a sheet or a complete sheet file permits that a pin does not have both changes, and only for the pins of this part or of this sheet. The pin must then have the net of the side that the decision selected. An open conflict counts as the side of the person.

- `connections.result` is `decided` if a change of a connection was lost because of such a decision, and `open` while decisions are missing. `decided_pins` is the number of these pins, and `first_decided_pins` names them.
- `lost_requested_pins` is the number of the pins that do not have a change of the proposal, and no decision is the reason. The preview is then blocked.
- A decision about a wire, a label or a symbol definition never permits another net, because the files do not show which pins it changes.
- If a part has more than one unit, the same decision is necessary for each unit.

### Design changes and findings

`net_class_changes` lists the net classes that are different from what both changes together give. A sheet does not show the net of a net class directive, so a decision about a directive never permits this silently. Each entry has the `class`, up to 16 `nets`, the `net_count`, and the `result`: `missing` if these nets do not have the class although a change gives it, or `extra` if they have it although no change gives it. For example, `--keep` against a directive in a sheet that is used two times gives one entry with two nets. If the nets are correct, accept the entry with `--keep`. If they are not, correct the directive in KiCad or in the proposal. The list comes after the decisions about all items. Without a decision about an item, such a difference blocks the preview. There is one exception: if each pin of the net came from another net, Copperline cannot know if a side took the class away, so you can always accept the entry.

`design_changes` compares what KiCad reads from the current project and from the result. That is exactly what the apply changes. A change has `"requested": true` only if the proposal has the same change, or if your decision for the proposal makes it. Copperline examines each kind of change: also the class and the name of a net, and the type of a pin. A change with `"requested": false` blocks the preview (`unexpected_change`), except a net class that you accepted in `net_class_changes`. Only a new reference or a new name of a sheet or net does not block. A requested change that the result does not have blocks the preview too (`requested_change_missing`), except if the person changed the same item, removed its part or its sheet, or decided against it.

`findings` compares the electrical rules check of the current project with that of the result: `new`, `fixed`, `unchanged` and `excluded`. A new finding, a new exclusion, a rule that is now ignored and another setting of the rules check (`rule_setting_changed`) each give `needs_review`, because a setting can hide a finding. KiCad takes some items of a finding at random. Copperline makes [these findings](schematic-check.md#findings-of-kicad) depend on the files only.

**A finding is `unchanged` only if [each input that KiCad reads for its rule](schematic-check.md#the-inputs-of-a-rule) is the same,** because the report of KiCad does not say which object, unit or text has the fault. So a change of an input gives `needs_review`, with a `new` and a `fixed` finding, for example each change of a net with a finding of this net. A harmless change of the net, for example a new correct pin, has the same effect. A change of another part or net does not, and neither does a net that only moves. If [an input is not sure](schematic-check.md#inputs-that-are-not-sure), for example because a text names a field of another part, the finding gives `needs_review` in each preview. [KiCad does not report some faults](schematic-check.md#faults-that-kicad-does-not-report), and Copperline does not see them. For three of the rules, KiCad examines only one object of the net, so a `fixed` finding of `net_not_bus_member`, `bus_to_bus_conflict` or `no_connect_connected` also gives `needs_review`.

### Reviews

`affected_approvals` has one object for each review next to the project, with the decisions and results that the change makes obsolete and those that stay ([format](review.md#affected-decisions)). `summary` has the numbers of the decisions that become obsolete or apply again. The list is `null` if the command stopped before it.

The apply adds no record to a review, because the changed files have other digests. It does not read the reviews again: `copperline review` shows their state after it. The undo of the checkpoint [reopens each decision](transactions.md#reviews), so the old files do not get their old approval back. If it cannot do this, the undo does not start.

An edit that puts approved files back is different. These are the exact bytes that the person approved, so the approval applies again. The list shows it as `current_again`.

## What is not checked

`outstanding_checks` lists it. A preview does not examine if texts overlap, and it does not calculate voltages, power or temperatures. Run `copperline check schematic` and `copperline check requirements` on the changed project. If the project has a board, update the board from the schematic in KiCad.

## Limits

The limits of [the inspection CLI](inspect-cli.md) apply. The project can have 16 MiB for each file and 64 MiB for all files, with its boards. Only a [board edit](board-edits.md) permits a larger board. The command examines the sizes of the files before the copy. A refusal by this check names the limit, the file and its size, and keeps the earlier preview. A later refusal, for example for an unknown `--edit-ref` (`invalid_target`) or for merged files above 64 MiB, removes the earlier preview. One change can have 4096 items, 512 changed connections, 256 decisions, 64 scopes and 256 files. If two parts have exchanged units and the revisions have no common unit for each part, the command stops (`units_exchanged`). If the person and the proposal each add a part with the same reference, it stops too (`duplicate_reference`), and one of them must get another reference. An error of one revision names this revision. If the list of differences between the baseline and the current project is longer, the command stops (`limit_exceeded`), because a person must be able to decide about each one. A difference that is only a note, for example a new reference, does not count. A net can have 63 net classes and `Default`, the names of changed classes can have 127 bytes, and 64 classes can be different. With more, Copperline cannot compare the classes, and the preview is `blocked` (`unexpected_change`).

## Tests

| Test | Contents |
| --- | --- |
| `unit_eval` | The nets that two changes and a decision together give, the pairs of findings and the next command |
| `installed_eval` | Recorded answers of KiCad: each refusal, an edit of a value, a proposal, conflicts with three values, line ends and places of the preview |
| `installed_eval_merge` | Recorded answers of KiCad: decisions beside a lost connection, scopes with a reference, variants, net classes and directives |
| `installed_eval_parts` | Recorded answers of KiCad: values from the project settings, and new and removed parts, places and connections |
| `installed_eval_apply` | Recorded answers of KiCad: new and removed units, the sources and the records of a preview, links, an apply that stops at each step with its recovery, and the decisions of two reviews before the change, after it and after its undo |
| `installed_eval_real_kicad` | KiCad 10: a moved channel, a note, a field, a reference and a fitted state stay after a regeneration (H3), and one value in one of two similar channels changes one sheet only (H4) |
