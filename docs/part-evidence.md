# Part evidence

`copperline check part` compares one reviewed part record with the installed official KiCad 10 symbol and footprint libraries. It is read-only and offline. It does not write to a project or to a library, and it does not create a symbol.

**The result is evidence for a reviewer. It is not an approval.**

```sh
copperline check part fixtures/part-evidence/records/resistor.json
copperline check part <record.json> --reviewed <binding.json>
copperline check part <record.json> --open-symbols
```

The command uses the same toolchain discovery and trusted machine settings as [the inspection CLI](inspect-cli.md): `KICAD_CLI`, `KICAD_SHARE` and `COPPERLINE_KICAD_TIMEOUT_MS`.

## Outcomes and exit status

| Outcome | Meaning | `generation_request_permitted` | Exit |
| --- | --- | --- | ---: |
| `verified_match` | The record is complete. One stock symbol and the footprint agree with it. | `false` | 0 |
| `confirmed_miss` | The record is complete, the footprint agrees and the search read every installed library. Each symbol is ruled out by a [proved difference](#proved-differences), or a reviewer rejected all open symbols in a [reviewed rejection](#reviewed-rejection). | `true` | 3 |
| `unresolved_evidence` | Evidence is missing, in conflict, changed or ambiguous, or the search is incomplete. | `false` | 3 |
| `unavailable_installation` | No supported KiCad installation is available, or its version check failed. | `false` | 5, 6 or 7 |
| `null` | The input or the command line is not valid. | `false` | 2 |

Exit 1 is an internal or output error. Exit 5 is a tool failure, 6 is a timeout and 7 is a missing or unsupported installation.
`ok` is `true` only for `verified_match`.

Only `confirmed_miss` permits a request to create a symbol ([issue #12](https://github.com/Gopalzz-work/copperline/issues/12)). This command does not make that request.

## Part record

The record is JSON with the schema `copperline.part.v1`. One record describes one orderable part in one package. See [the example records](../fixtures/part-evidence/records).

| Member | Content |
| --- | --- |
| `schema` | `copperline.part.v1` |
| `manufacturer`, `orderable_id` | The manufacturer and the full orderable identifier |
| `source` | `title`, `locator`, `revision` and `sha256` of the manufacturer document |
| `package` | `name`, `terminal_count`, `pitch_mm`, `body_mm` (`[length, width]`), `numbering` and `evidence` |
| `libraries` | `symbols` and `footprints`: the KiCad version of the reviewed libraries, for example `10.0.9` |
| `symbols` | `names`: stock symbol names for this part. `generic`: full identifiers such as `Device:R` |
| `footprint` | The full footprint identifier, for example `Resistor_SMD:R_0603_1608Metric` |
| `model` | `{"applicable": true, "name", "revision", "sha256"}` or `{"applicable": false, "reason"}` |
| `pin_evidence` | The page or table of the pin table |
| `pins` | The physical pin table |
| `alternate_packages` | Pin tables of other packages of the same part: `name`, `evidence` and `pins` with `number` and `function` |
| `ratings` | `recommended` and `absolute_maximum`, as two separate lists |
| `reviewed_rejection` | Optional. The statement of a reviewer about the open symbols. See [Reviewed rejection](#reviewed-rejection). |

`pitch_mm` and `body_mm` can be `null`, but one of them is necessary. `numbering` is `counterclockwise`, `two_terminal` or `other`. Use `other` for a grid (BGA) and for a connector with numbers such as `A1`. A number has 1 to 15 printable ASCII characters without a space, `"`, `,`, `[` and `]`.

Each entry of `pins` has these members:

| Member | Content |
| --- | --- |
| `number` | The physical pin number |
| `function` | The manufacturer function name |
| `symbol_names` | Optional. Other names that a symbol can use for this function, at most four. An empty string accepts a symbol pin without a name. |
| `type` | A KiCad electrical type: `input`, `output`, `bidirectional`, `tri_state`, `passive`, `free`, `unspecified`, `power_in`, `power_out`, `open_collector`, `open_emitter` or `no_connect` |
| `unit` | 1 through 64, or 0 for a pin that is common to all units |
| `polarity` | `none`, `anode`, `cathode`, `positive` or `negative` |
| `exposed_pad`, `no_connect` | `true` or `false`. Both are necessary. |
| `pads` | The footprint pads of this pin |

Each rating has `parameter`, `conditions`, `unit`, `evidence` and at least one of `min` and `max`. The values are JSON numbers. The units are those of [requirements validation](requirements.md).

### Missing, conflicting and invalid content

These results are separate:

- **Missing information.** An omitted member, an empty text, a placeholder (`TBD`, `TBC`, `TODO`, `UNKNOWN`, `?`) or the type `unspecified`. The result is `unresolved_evidence` with the reason `missing_evidence`. `missing_information` lists each item with its path and pin.
- **Conflicting statements.** The result is `unresolved_evidence` with the reason `conflicting_evidence`. `conflicts` lists each item. The codes are `duplicate_pin`, `duplicate_pad`, `terminal_count_conflict`, `no_connect_conflict`, `polarity_conflict`, `unit_conflict`, `ambiguous_symbol_name`, `numbering_conflict`, `alternate_package_conflict` and `rating_conflict`.
- **Shared symbol names.** Two pins of one unit with different functions cannot accept the same symbol pin name. This gives `ambiguous_symbol_name`. The two passive terminals of a part with exactly two pins and no polarity are an exception. An exposed pad can share the name of its pin.
- **Invalid input.** The exit status is 2 and `error.reason` is `unsupported_field`, `duplicate_field`, `malformed_field`, `invalid_value`, `invalid_number`, `invalid_json`, `unsupported_schema`, `limit_exceeded`, `missing_file`, `unreadable_file` or `usage`. `error.path` gives the member. An unknown member is always an error.

An omission does not cause a conflict. For an incomplete or conflicting record, the command does not search the libraries.

A recommended limit outside the absolute maximum rating of the same parameter is a `rating_conflict`. Two values of the same limit for the same parameter and conditions, a minimum above a maximum, and units of different dimensions are also conflicts. One entry can state the minimum and another entry the maximum. The comparison of `parameter` and `conditions` ignores the case of ASCII letters and the spaces before and after the text. Other differences make another parameter. Copperline never uses an absolute maximum rating as an operating limit.

## Search

The installed `sym-lib-table` gives the list of libraries. The command reads each listed library, each symbol and each `extends` alias. An alias uses the pins of its base symbol, and its own footprint and filter statements replace those of the base.

A search is complete only if every row was read. A missing, unreadable, malformed, too large or empty library (`library_empty`), a duplicate symbol, a broken alias or an unsupported row makes it `incomplete`. An incomplete search always blocks the result, also when a compatible symbol was found.

The command selects a symbol in this order:

1. A symbol with the name `orderable_id`.
2. The entries of `symbols.names`, in order.
3. The entries of `symbols.generic`, in order.

Two libraries can have the same name. Then only one full identifier in `symbols.generic` selects a symbol; without it, the result is `ambiguous_symbol`.
The command never selects a symbol that the record does not name. If no named symbol is compatible, each symbol in this table blocks a confirmed miss:

| Blocker | Unnamed symbol | List in `search` |
| --- | --- | --- |
| `unlisted_compatible_symbol` | It is compatible. A reviewer can add its name to the record. | `compatible_unlisted` |
| `package_filter_conflict` | Its pins agree, but its footprint statements exclude the reviewed footprint. | `excluded_unlisted` |
| `unconfirmed_functions` | No proof rules it out, but the record does not confirm each pin name or pin number, or only one body style agrees. A reviewer can add the names to `symbol_names`. | `unconfirmed_unlisted` |
| `type_or_unit_conflict` | No proof rules it out, but an electrical type or a unit differs. A reviewer must compare the types and units. | `type_or_unit_unlisted` |

These symbols are the *open symbols*. A symbol that the record names, or that has a similar name, blocks a miss in the same way. The footprint filter of a symbol never removes it from the count.

`search` has the full count and the first 16 identifiers of each list, in the order of the libraries. `blockers` shows the first four of each list. Use `--open-symbols` for the complete list.

### Reviewed rejection

Many stock symbols have the same pin numbers. In KiCad 10.0.8, 2,360 symbols have the pins 1 through 8, and 940 symbols have the pins 1 and 2. A symbol can also leave out a pin without a function, or have one more. Thus a record with many `passive` or `no_connect` pins has more open symbols, for example 2,034 for one connector and 4,561 for one diode with two pads. Of the 22,808 stock symbols that are not power symbols, about 20,000 are open for a record with 64 passive pins. For such a part, no proof rules out each symbol. The result is `unresolved_evidence`, also if no stock symbol is correct. Then a reviewer can examine the open symbols and reject them:

1. Run the check with `--open-symbols`. `open_symbols.symbols` lists each open symbol: `library_id`, `definition_hash`, `reason` (why no proof rules it out), `differences`, `number_differences`, `named_required`, `package_fit` and `basis`. The symbols that the record names, or that have a similar name, are first. Then the symbols with the fewest unexpected pin numbers are first (`number_differences`), and then the symbols with the fewest differences. **This order is not a proof. Read the complete list.** In a measurement with 499 stock symbols of KiCad 10.0.8, each record had only data sheet names, one unit and one other type. The correct symbol was the first one for 260 records. It was after position 10 for 108, after position 32 for 48, after position 100 for 28 and after position 500 for 8. The largest position was 1,570.
2. If a symbol is correct, add its name to `symbols` and its pin names to `symbol_names`. Do not reject it.
3. If no symbol is correct, add `reviewed_rejection` to the record. Copy `open_symbols.count` and `open_symbols.digest`.

```json
"reviewed_rejection": {
  "reviewer": "R. Example",
  "date": "2026-12-22",
  "reason": "No open symbol has the serial interface on pins 1, 2, 5 and 6.",
  "symbol_count": 2359,
  "digest": "fnv1a64:0123456789abcdef",
  "named_symbols": []
}
```

If `reviewed_rejection` is present, each member is necessary. `date` is `YYYY-MM-DD`. `symbol_count` is 1 through 32,768. `named_symbols` has at most 1,024 full identifiers and can be empty. A repeated entry is an `invalid_value`.

The digest covers the checker version, each member of the record except `reviewed_rejection`, the KiCad build, both library tables, all symbol libraries, the footprint, and each open symbol in order with its definition hash, reason and package fit. Each change of them makes the statement stale. Spaces between the members do not change the digest. Another order of the members and another form of a number do.

These symbols need their own entry in `named_symbols`, because they are the most probable ones:

- An open symbol that the record names, or that has a similar name.
- An open symbol whose pins all agree and whose footprint statements exclude the reviewed footprint.

`named_required` is `true` for each of them, and `open_symbols.named_required` is their number.

A statement never rejects a compatible symbol, never completes an incomplete search and never resolves missing or conflicting evidence.

| `reviewed_rejection.status` | Blocker | Meaning |
| --- | --- | --- |
| `accepted` | None | The miss rests on the statement. `reason` is `reviewed_rejection`. |
| `stale` | `stale_rejection` | The digest differs. The record, the libraries, the rules or the statement changed. |
| `partial` | `partial_rejection` | A symbol that needs its own entry has none. |
| `contradictory` | `contradictory_rejection` | A symbol is compatible, a symbol in `named_symbols` is not open, or the count differs. |
| `named_limit_exceeded` | `named_rejection_limit` | More than 1,024 symbols need their own entry, so no statement is accepted. State the names or the footprint of the part more exactly. |
| `limit_exceeded` | `rejection_limit` | More than 32,768 symbols are open. The list and the digest are not complete, so no statement is accepted. |
| `not_compared` | `incomplete_search` | The search did not run or is not complete. |

A statement that omits a member gives `missing_evidence`.

For a miss that rests on a statement, the report has the `reason` `reviewed_rejection`, the reviewer, the date and the text of the statement, and the item `reviewed_rejection` in `not_checked`. `binding.miss_basis` is `reviewed_rejection`. For a miss without open symbols, it is `proved_differences`. A tool that reads `generation_request_permitted` must show this to the person who approves the new symbol.

**The digest is not a signature.** A person or a tool that can edit the record can also write a statement with any name. Copperline checks only that the statement belongs to this list. It does not check who wrote it, and it does not find a wrong decision. Human approval is the subject of [issue #25](https://github.com/Gopalzz-work/copperline/issues/25).

### Symbol check

A name match is not sufficient. The command compares each physical pin number, function name, electrical type and unit.

| Finding | Meaning |
| --- | --- |
| `missing_pin`, `extra_pin` | The symbol has fewer or more pin numbers than the record. |
| `swapped_pin` | Two or more functions changed places. See [Proved differences](#proved-differences). |
| `electrical_type_mismatch` | The electrical types differ. A passive pin at the position of a typed pin with the same name is the KiCad form of a repeated supply pin and is accepted. |
| `unit_mismatch` | The pins are not grouped into the same units. The unit numbers themselves can differ. |
| `conflicting_symbol_pin` | The symbol has the same number twice with different data. |
| `polarity_mismatch` | The record states a polarity and the symbol name (`A` or `K`, `+` or `-`) has the opposite meaning. The status is `unconfirmed`. |
| `power_symbol` | The symbol is a power symbol. |
| `function_unconfirmed`, `function_not_stated`, `polarity_not_stated` | The record does not confirm the pin name, or the symbol has no name. The status is `unconfirmed`. |

#### Proved differences

A wrong proof can permit a new symbol although the correct stock symbol is installed. Thus only these differences rule out a symbol without a reviewer:

| Reason | Why it is a proof |
| --- | --- |
| `extra_pin`, if the symbol gives the pin a function: each type except `passive`, `free`, `unspecified` and `no_connect` | The symbol has a signal or a supply at a pad that the part does not have. The pin has a number, and it is not another number of a known terminal (see the next table). |
| `missing_pin`, if the record gives the pin a function: the same types, and not an exposed pad or a repeated function | The symbol does not connect a signal or a supply of the part. |
| `missing_pin`, if the symbol has no connected pin of the part | The symbol cannot connect the reviewed footprint. |
| `swapped_pin` between pins of different kinds | The symbol names lead back to the first pin: pin A has the name of pin B, and pin B has the name of pin A. A cycle can have more pins and can cross units. No pin in the cycle has a name of its own. A pin on a path between two cycles is not a part of a cycle. |
| `power_symbol` | A power symbol is a net name and not a part. |

All other differences are not a proof:

| Reason | Why it is not a proof | Effect |
| --- | --- | --- |
| A symbol repeats a name, for example `GND` at pin 1 and at the exposed pad | The other pin also has the name correctly. | `function_unconfirmed` |
| A pin has the name of another pin, and that other pin has an unknown name | A symbol can use other words. For example, the record has `AGND` and `GND`, and the symbol has `GND` and `PGND`. | `function_unconfirmed` |
| The names of the two passive terminals of a part without polarity changed places | The terminals can change places. | `function_unconfirmed` |
| An electrical type, a unit, or a repeated number with another type or unit | A data sheet does not state KiCad types or units, and stock symbols differ in them. For example, the current sense pin of a stock motor driver is `passive`. | Blocks as `type_or_unit_conflict`, also if the record confirms no pin name. |
| `missing_pin` for a pin with `no_connect` or for an exposed pad | A symbol can leave out a pin without an internal connection. Many stock symbols do not have the exposed pad. | `unconfirmed` |
| `missing_pin` for a pin whose function another pin of the symbol has | The symbol can show two equal pins one time. | `unconfirmed` |
| `missing_pin` or `extra_pin` with the type `passive`, `free` or `unspecified` | The type does not say what the pin does. It can be a shield, a case, a tab, a mounting pad or a substrate. | `unconfirmed` |
| `extra_pin` with the type `no_connect` | The stock footprint can leave out the pad of such a pin. | `unconfirmed` |
| `extra_pin` that is another number of a known terminal | The pin has the name or the position of another pin of the symbol, for example a tab. Or its number is a pin number of the record. Or it can be the exposed pad: data sheets do not agree on that number. | `unconfirmed` |
| `swapped_pin` between pins of the same kind: the same type and polarity, and names that differ only in digits or in one letter | Data sheets do not agree on which of two channels is the first one, for example `OUT1` and `OUT2`. The rule compares only the names, so it also covers names that are not channels, for example `C` and `E` or `S` and `D` of a transistor, and `CANH` and `CANL`. Such a symbol with a wrong pinout is open with the finding `swapped_pin`. It is never selected, and a reviewer must reject it. | `unconfirmed` |
| `swapped_pin` at a symbol pin with alternate functions | The name in the symbol is only one of the functions of the pin. | `unconfirmed` |
| `polarity_mismatch`, `polarity_not_stated` | A name such as `A` can have another meaning. | `unconfirmed` |
| The footprint statements of the symbol | The same part can use another footprint name. | `package_filter_conflict` |
| Pads, pitch, body, pad order and exposed pad of the footprint | These compare the record with the footprint, not with a symbol. | Each finding blocks the result as `footprint_mismatch`. |

A proof is only as good as the record. The type of each pin must say what the data sheet says:

- Use `passive` or `no_connect` for a pin that the data sheet reserves, uses for a test or connects to the substrate. A symbol can leave out such a pin. With another type, `missing_pin` is a proof.
- State the same function for pins that the data sheet connects internally. With the functions `GND1` and `GND2`, a symbol that has only one of them is ruled out.
- Set `exposed_pad` for each exposed pad. If a symbol gives a function to the exposed pad and the record has no such pad, the symbol is ruled out as another package.

The command compares each body style of a symbol separately. `body_style` in a finding gives the style of a symbol with more than one. If only some styles agree, the status is `unconfirmed`, because a sheet can show each style.

An incompatible candidate that agrees with a table in `alternate_packages` has the name of that package in `alternate_package`. It is not selected.

The footprint property and the footprint filters of the symbol give `package_fit`: `accepted`, `excluded` or `not_stated`. An excluded symbol is not selected.

### Footprint check

| Check | Rule |
| --- | --- |
| `pads` | The pad numbers of the footprint and the record are the same. |
| `pitch` | The smallest distance between two terminals in one row or column agrees within 0.01 mm. Two pads at one position give the distance 0, for example `A1` and `B12` of some USB connectors. For such a footprint, state `body_mm` and set `pitch_mm` to `null`. |
| `body` | The fabrication outline agrees within 0.15 mm on each side. Some KiCad outlines, for example SOT-223, are the maximum body and not the nominal body. If the package drawing gives limits, `body_mm` can be the maximum. Say so in `evidence`. Then a [comparison with an import](datasheets-md.md) does not confirm the body, because the import reads only the nominal body. |
| `pad_order` | For `counterclockwise`, the pads go around the package in number order. For `two_terminal`, pad 1 is on the left. For `other`, the order is not checked. |
| `exposed_pad` | A heat sink pad must be an exposed pad in the record. A stated exposed pad must be the largest pad. An exposed pad must have a number. If the record states no exposed pad and a numbered pad between the terminals is larger than each terminal at the edge, the state is `not_checked`. |

A copper pad without a number is an exposed pad if it has the heat sink mark, or if it is a surface pad between the terminals and larger than each terminal. It gives `unnumbered_pad` and blocks the result. The command counts all other copper pads without a number in `unnumbered_copper_pads` and gives `exposed_pad` the state `not_checked`. Examples are mounting pads of connectors. Paste pads and unplated holes are not copper pads.

The name in the footprint file must agree with the identifier. If not, the result is `footprint_name_mismatch`. Thus a file system that ignores case also needs the exact name.

`not_checked` in the report always lists what the command did not check. `pad_order` finds pads that changed places. It does not find a shift of all pad numbers around the package (`pad_rotation`). A person must compare the position of pad 1 with the package drawing.

## Report

The report has the schema `copperline.part-check.v1`. `complete` is `true` only for a verified match or a confirmed miss. `search.status` describes only the library search: it can be `complete` while the check is not complete, for example with open symbols. `selection` gives the library identifier, the `extends` base, the library revision, the hashes, the pin map and the pads of hidden symbol pins (`hidden_pins`). `candidates` gives each named or similar symbol with its findings. `open_symbols` gives the count and the digest of the open symbols, and with `--open-symbols` the complete list. `reviewed_rejection` gives the statement of the record and its status, or `null`. `blockers` says what is missing or wrong. `changed` is always `false`.

All `fnv1a64:` hashes find accidental changes. They do not resist a person who makes a collision on purpose.
Copperline does not read the manufacturer document or the model. It reports the SHA-256 values from the record.

## Reviewed selection and upgrades

A verified match or a confirmed miss has a `binding` object with the schema `copperline.part-binding.v1`. It contains the version of the comparison rules (`checker`) and the hashes of the record, the library tables, all symbol libraries, the selected library, the symbol definition and the footprint, plus the KiCad build and the pin map. Save this object after the review:

```sh
copperline check part record.json > report.json
jq .binding report.json > binding.json
copperline check part record.json --reviewed binding.json
```

A later check with `--reviewed` compares each item. `review.status` is `current`, `stale` or `not_compared`.

- A change of the checker version, the record, the KiCad build, a library table, the selected library, the symbol, the footprint or a pin map entry makes the review `stale`. The result is `unresolved_evidence` with the blocker `stale_review`.
- `review.changes` lists each reviewed and target value, also for each changed pad mapping.
- A change in another symbol library is reported for a match and does not make it stale. It makes a confirmed miss stale.
- Equal hashes are not sufficient. The reviewed outcome, symbol and pin map must also be the result of the new search. If not, the review is `stale` with the change `outcome`, `symbol_selection` or `symbol_pin_*`. A reviewed miss never hides a compatible symbol.
- A binding without `checker` is from an earlier version and is always `stale`.
- For a confirmed miss, `miss_basis` says what the miss rests on: `proved_differences` or `reviewed_rejection`. Another basis makes the review `stale`. The comparison uses the basis only if the search is complete and the new result is a miss. With an unavailable installation or an incomplete search and no other change, `review.status` is `not_compared`. A binding of a match does not have this member. The digest covers it.
- A missing or unreadable library, or a missing symbol, blocks the result. Copperline does not use another symbol and does not permit a new symbol.
- If another named symbol is compatible, `review.possible_substitution` shows it with its changed mappings. `applied` is always `false`.

The binding has a `digest`. A changed binding file gives `digest_mismatch`. The digest is not a signature: a person who can edit the file can also calculate a new digest. A binding does not record who reviewed it. For a miss that rests on a reviewed rejection, the hash of the record also covers the statement.

To do an upgrade check, set `KICAD_CLI` and `KICAD_SHARE` to the target installation and use the old binding. A new KiCad version also needs a new review of `libraries` in the record.

## Limits

| Item | Limit |
| --- | ---: |
| Record or binding | 262,144 bytes, 20,480 JSON values, depth 16 |
| Pins, pads, pads for each pin | 512, 1,024, 64 |
| Ratings in each list | 64 |
| Alternate packages, pins in all alternate tables | 4, 1,024 |
| Names in `symbols.names` and in `symbols.generic` | 8 each |
| Stored missing or conflicting items | 64 (`issue_count`, `missing_count` and `conflict_count` give the full numbers, and `issues_truncated` is `true` if items are not shown) |
| Library file | 33,554,432 bytes, 8,388,608 tokens, 4,096 symbols |
| Library table rows | 512 |
| Pins of one symbol, pads of one footprint | 4,096 each |
| Alias depth, body styles of one symbol | 8, 16 |
| Stored candidates, blockers | 32 each |
| Stored identifiers in each list of unnamed symbols | 16 |
| Open symbols in the complete list | 32,768 (`open_symbols.complete` is `false` above it) |
| Entries in `named_symbols` | 1,024 |

An input above a limit gives `limit_exceeded`. A library above a limit makes the search incomplete. More than 32 candidates also make it incomplete.

A check of the 223 symbol libraries of KiCad 10.0.8 took about two seconds on one local Linux container. This is an observation, not a performance budget.

## What this command does not do

- It does not read the manufacturer document, the model file or the network. A person must compare the record with the document.
- It does not check the function of a copper pad without a number or the connections of a hidden symbol pin.
- It does not check the pin 1 mark, the polarity mark or other footprint graphics.
- It does not read project-local, user or `KICAD10_SYMBOL_DIR` libraries. It uses the tables of the selected installation only.
- It does not create, copy or edit a symbol.
- It does not check the identity of a reviewer and does not record an approval.

## Tests

The records and libraries in `fixtures/part-evidence` are original synthetic data. The records in `stock` exist only to test the lookup in the real KiCad libraries. `rj45-halo.json` has the pads of one stock connector footprint. `ruled-out.txt` lists the stock symbols that the pads of their own stock footprint rule out, with the reasons. Four records name real KiCad symbols. `no-stock-sensor.json` has a pin table that no stock symbol has, but its pin numbers are usual. They are not data sheets. Do not use them for a design.

| Behaviour | Test |
| --- | --- |
| Record schema, omissions, conflicts, limits and binding format | `unit_part_record` |
| Library reader, symbol and footprint checks, body styles, open symbols, reviewed rejections, selection and reviewed result | `unit_part_library` |
| Outcomes for resistor, diode, amplifier, regulator, swapped pads, wrong pitch, wrong body, incomplete search, open symbols and reviewed rejections | `installed_part_evidence` |
| Stale results, changed evidence, missing target library and substitutions | `installed_part_review` |
| Each symbol against a record with the pads of its own footprint | `unit_part_library` for the libraries in `share` and `sweep`, `installed_real_part_evidence` for the real libraries |
| Real KiCad 10.0.9 libraries | `installed_real_part_evidence`, only in the hosted `production` job |
| Parsers with hostile input | `fuzz_replay` and `engine-fuzz`, modes `part-record`, `part-binding`, `klib-table`, `klib-symbol` and `klib-footprint` |
