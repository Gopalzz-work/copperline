# Merge of a sheet

`cp_sheet_merge` in `engine/src/sheet_merge.h` puts the changes of a proposal into the current sheet of a person.
It has three inputs: the accepted baseline, the current file and the proposal. It uses the file format of KiCad 10.

## Result

- The result is the text of the current file. Only the statements that the result takes from the proposal have other bytes.
- If the proposal has no change, the result is equal to the current file, byte for byte.
- A new statement gets the line ends of the current file.
- A new object goes after the last object of its kind.

## Identity

An object is known by its UUID, and an embedded symbol definition by its name.
A field is known by its name, a symbol pin by its number, and a sheet pin by its UUID.
The reference and the unit are known by the project and the sheet path of the instance, and a design variant also by its name.

KiCad gives a UUID to each object without one when it saves the file.
The merge finds the partner of such an object by its content.

## A file that KiCad saved again

The merge compares meaning, so a file that KiCad only saved again has no change. We measured KiCad 10.0.8:

| KiCad changes | The merge |
| --- | --- |
| `generator` and `generator_version` | ignores them |
| The `Reference` field of a sheet that the project uses more than once | compares the instances. The field shows only one of them |
| The form of a number, the order and the white space of statements | compares values |
| A missing statement gets its default, for example `(dnp no)` or `(in_bom yes)` | a default is equal to a missing statement |
| New empty fields, and `Intersheetrefs` of a global label | ignores them |
| New UUIDs of pins and objects | ignores those of symbol pins, and finds the objects by content |

## Rules

| Change | Result | Decision |
| --- | --- | --- |
| Only the proposal | proposed | no |
| Only the person | current | only for an electrical statement |
| Both, equal | current | no |
| Both, different | current | yes, it is a conflict |
| Both changed a position or a text style | current, with `position_kept` | no |
| The proposal moves a locked object | current | yes, it is a conflict |
| The proposal removes an object that the person only moved | removed | no |
| The proposal removes an object that the person changed | current | yes, it is a conflict |
| The person removed an object that the proposal changed | removed | yes, it is a conflict |
| The person removed an object that the proposal only moved | removed | only for an electrical object |

Electrical statements are the value, the footprint, the part number, `dnp`, the use in the bill of materials, on the board and in the simulation, the symbol, its definition, and a sheet and its file.
A design variant is one statement. It has the class `use`, because it can change the fitted state, the use and the value. If it has only fields without an electrical meaning, it has the class `field`. KiCad writes only what is different from the symbol, so `(dnp no)` in a variant is a statement. A variant that has only its name is no change.
A new reference needs no decision.
Wires, labels and power symbols have the class `wiring`. A sheet does not show if a net changed, so the caller must compare the netlists.

`KEEP` and `TAKE` are valid for each item. `KEEP` gives the statement of the current file, and `TAKE` that of the proposal.
The ID of an item is a hash of the difference. If the difference changes, the decision is not valid for the new one.
The ID uses the complete texts. The item shows at most a part of a long text: the part around the first difference, with `...` at each place where it is cut.
All changed positions of one object with one source are one item.

A symbol of the result needs its definition. The definition then stays, or comes with the symbol, whatever its own item says. Such an item has `overruled`.

If the baseline is empty, both sides added the file. Then each difference is a conflict, also a position.

## Refused input

| Reason | Cause |
| --- | --- |
| `malformed_sheet` | The text is not a KiCad sheet, or a statement has words after a group |
| `ambiguous_identity` | Two objects have one UUID, or two definitions have one name |
| `other_format` | The current file and the proposal have different format versions |
| `other_sheet` | The current file and the proposal have different sheet UUIDs |
| `limit_exceeded` | More than 65536 objects, 262144 statements, 8192 statements in one object, or a full output |
| `merge_failed` | The result does not have the planned statements |

The merge reads its result again and compares it with the plan. `merge_failed` is thus a defect of the merge, and the caller must not use the result.

If the list is full, `omitted` is not zero. The caller must then stop, because a person cannot see all changes.

## Limits of the method

- The hashes have 64 bits and find differences. They are no protection against a file that somebody made to collide.
- An instance is known by its project name. If a person gives the project another name, each instance is a change of the person.
- The merge does not check if the result is correct electrically. The caller must do the checks of KiCad with the result.

## Tests

`unit_sheet_merge` has one case for each rule with the exact bytes of the result, and 400 random pairs of independent edits.
The fuzz mode `sheet-merge` merges three sheets from one input. It fails if the merge refuses its own result, or if a proposal without a change changes a byte.
