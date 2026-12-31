# Proof of a board with KiCad

Copperline uses the design rules check of KiCad as the independent proof of a board. KiCad can show no violation when a check did not run, when a weaker rule hides a stricter limit, or when its list is cut. This proof finds these cases. It never calls them a pass.

## Command

```sh
copperline check board <board.kicad_pcb> [--baseline <earlier.kicad_pcb>]
    [--from N] [--limit N] [--report short|full]
```

An agent uses the tool [`prove_board`](mcp-server.md#board-tools). It gives the short report. The server stops each call after its `--time-limit-ms`: 2 minutes without this option, and at most 10 minutes. A large board can need more time, so start the server with a larger value, or use the command line.

The project file `<board>.kicad_pro` must be in the same directory. Copperline also uses the schematic, the custom rules `<board>.kicad_dru` and the table `fp-lib-table` of this directory. With `--baseline`, it proves an earlier state of the board too, with the project files in the directory of that state, and compares the two. See [Comparison with an earlier state](#comparison-with-an-earlier-state).

| Exit code | Meaning |
| --- | --- |
| 0 | The verdict is `pass`. |
| 3 | The proof ended with `fail` or `not_checked`. The problems have the reasons. |
| 1, 2, 4, 5, 6, 7 | The proof did not end. See the [exit codes](architecture.md). |

If the proof did not end, the document has the schema `copperline.board-proof-report.v1` with each value of `--report`. It has `"ok": false`, the verdict `not_checked` and an `error`. `error` has the `reason`, the `check`, the `object` that caused it, the `measured` value of this object, the `limit`, the `message` and the `recovery`. The document then has no `checks` or `findings`. `object` is the path of the board, the sheet, the project file or another file of the project, and it starts with the directory that you gave for the board or for the earlier state.

A request to stop, such as Ctrl+C, gives the error `stopped` and the exit code 6. This error names the board that you gave.

Copperline refuses a project if a private copy of it can give another result than the project:

| `reason` | Cause |
| --- | --- |
| `linked_board` | The path of the board is a link to a file with another name or in another directory. KiCad then takes the project beside the link. A link to the directory is permitted. |
| `linked_project` | The project file is a link to a file with another name or in another directory. |
| `unsupported_top_level_sheet` | The project has another top-level sheet than the root sheet `<board>.kicad_sch`. |
| `unsupported_drawing_sheet` | The drawing sheet file (`.kicad_wks`) of the board is not in the project directory. KiCad looks for text variables without a value in this file. The project can use `${KIPRJMOD}`, but no other variable, for its path. |
| `missing_file` | The project has no file with the name of its drawing sheet file. KiCad ignores this, but it can also find the file at another place. Correct the page settings of the board. |
| `unsupported_library_table` | The `fp-lib-table` of the project contains another table, has the project variable in another form than `"${KIPRJMOD}/..."`, or cannot be read. |
| `project_changed` | A file changed during the proof. |

KiCad works in a private directory below the directory for temporary files, with its own configuration. This directory must not be in the project (`temporary_in_project`) or in the [libraries of an installed KiCad](inspect-cli.md#commands-that-need-the-complete-search) (`invalid_destination`, or `probe_failed` in the libraries that the selected KiCad uses). If the search for installations reached a limit, the reason is `limit_exceeded`, also with `KICAD_CLI`. `copperline check board` removes it at the end, also after a time limit or a request to stop (Ctrl+C, or SIGHUP, SIGINT or SIGTERM on POSIX). The tool `prove_board` removes it at the end, after a time limit, after a cancellation, and if the client closes the input of the server. A signal to the MCP server during the call can leave this directory with a copy of the project, and so can a program that ends Copperline by force. If Copperline cannot remove the directory, the `recovery` of the error says so. One check of KiCad has 30 times the time of `COPPERLINE_KICAD_TIMEOUT_MS`. This is 300 seconds without a setting and at most 30 minutes.

KiCad compares a footprint with its library only if the project or the official libraries of KiCad have this library. A library that is only in the settings of the user gives a `lib_footprint_issues` warning for each of its footprints. If there are 199 of them, the list is cut and the verdict is `not_checked`. Add the library to the `fp-lib-table` of the project. A library with an official name always has its official path, also if the settings of the user give it another path.

## Result

The result is one JSON document. It has `"proof": "kicad"`. It never contains a result of Copperline's own checks.

| `--report` | Schema | Content |
| --- | --- | --- |
| `short`, or no option | `copperline.board-proof-report.v1` | The verdict, the number of checks with each result, and one page of findings. It has at most 3,000 bytes, or 16,000 with `--limit`, for a path of the board of up to 1,000 bytes. |
| `full` | `copperline.board-proof.v1` | The complete record, with the hash of each file, the name of each check and all findings. Keep this one for a release. `--from` and `--limit` have no effect on it. |

In the short report, `ok` is `true` only for the verdict `pass`. `findings` has the problems and the violations in one list. First are the problems with the verdict `fail`, then the violations that block a release, the other problems, the other violations, and the violations of the earlier state that are resolved or not known. `next` is the value for `--from` of the next page, and each page runs the checks again. A text of KiCad that needs more than 250 bytes in this report is cut and has `"cut": true`. An escape such as `\u202e` has 6 bytes, and a byte outside ASCII counts as two. An entry has at most 8 objects, and `object_count` says how many there are. The complete record has the full texts and all objects.

The rest of this document describes the complete record.

| `verdict` | Meaning |
| --- | --- |
| `pass` | Each mandatory check ran with a complete list and found nothing. |
| `fail` | There is a violation, an exclusion, an ignored mandatory check, a hidden violation, or a rules file that KiCad did not apply. |
| `not_checked` | There is no failure, but one part of the proof is missing. |

Only `pass` can support a release. `files` has the name and the SHA-256 of each file that Copperline copied for KiCad, so a release can compare them with its own files. The footprint libraries are not in this list: KiCad reads them at their place, and Copperline does not find a change of a library during the proof. `problems` gives each reason with a code, a subject and a count.

| Code | Verdict | Cause |
| --- | --- | --- |
| `rules_not_loaded` | `fail` | The test rule did not fire: a part of the rules file is wrong, or KiCad cannot read UTF-8 texts on this computer. `subject` is the rules file. |
| `violations` | `fail` | KiCad found violations of a mandatory check, or violations with the severity `error`. |
| `excluded` | `fail` | A person excluded a violation in KiCad. An exclusion is not a waiver. This includes an excluded warning, because KiCad reports the severity of the project for it, not that of the rule. |
| `mandatory_ignored` | `fail` | The project gives a mandatory check the severity `ignore`. |
| `hidden` | `fail` | A weaker rule, a local clearance or the severity of a rule hides a violation of a stricter limit. |
| `list_cut` | `not_checked` | The list has the maximum length of KiCad. `limit` is this length. |
| `nothing_to_check` | `not_checked` | The board has no track, via, copper pad or filled zone. A rule area is not copper. |
| `parity_not_run` | `not_checked` | KiCad did not compare the board with the schematic. |
| `rules_not_understood` | `not_checked` | KiCad applies the rules, but Copperline does not know a form at `line`. This includes each text variable, such as `${NAME}`, because KiCad replaces it before it reads the rules, also in a comment. |
| `rule_order` | `not_checked` | Copperline cannot prove the strictest limit of this constraint. A limit is a calculation, for example `1mm + 1mm`, or a time, two rules for an optional check have different severities, two rules have a limit for a group, a rule can have another limit at a place that KiCad does not examine, KiCad does not use the condition of a rule, the condition can have another result on the board of the stricter checks, or the silkscreen clearance of the board is larger than its edge clearance. See [Strictest limit](#strictest-limit). |
| `stricter_not_run`, `stricter_not_loaded` | `not_checked` | A necessary check with stricter rules did not run, or KiCad did not apply its rules. |
| `fills_not_copied` | `not_checked` | A zone of a footprint is filled. |
| `zone_rules` | `not_checked` | The board has two or more filled areas, and the condition of a rule for `physical_clearance`, or of a rule for `clearance` in a file with a weaker one, can be different for a filled area and its copy. KiCad does not compare two filled areas with `physical_clearance`, and it does not keep this distance between two zones of one net. Copperline knows that the result is the same for `NetClass`, `NetName`, `hasNetclass`, `hasExactNetclass`, `inDiffPair`, `hasComponentClass`, `memberOfFootprint`, `memberOfSheet`, `memberOfSheetOrChildren` and a comparison such as `A.Type == 'Track'`. |
| `zero_clearance` | `not_checked` | The project permits a clearance of 0: the minimum clearance of the board is 0, and a net class has the clearance or the differential pair gap 0, or the class `Default` has no such value. KiCad looks for a short only between two objects with a clearance above 0. |
| `tuning_profile` | `not_checked` | A net class has a tuning profile, and the severity of `tuning_profile_track_geometries` is `ignore`. This is the default of KiCad. |
| `class_priority` | `not_checked` | A net has two net classes, and KiCad uses the smaller clearance or microvia diameter of the two, or only one of their two tuning profiles. Copperline also reports it if it cannot test this: a project has more than 64 classes, or the name of a class is very long or has a special character, such as a quote. |
| `microvia_size` | `not_checked` | The board has a microvia, and the microvia diameter of a net class is below the minimum of the board, or the class `Default` has none. KiCad then does not use this minimum. |
| `pair_clearance` | `not_checked` | The board has a differential pair, and the gap of the class `Default` or of another class of the net is below the clearance of its net class. KiCad then uses the gap as the clearance. |
| `negative_clearance` | `not_checked` | The project has a clearance below 0 to the board edge or to the silkscreen, and KiCad then does not do this check. Projects of KiCad 5 have the clearance -0.01 mm to the edge. |
| `not_examined` | `not_checked` | The board has objects or distances that KiCad does not examine in this check. `count` is the number of the objects. See [What KiCad does not examine](#what-kicad-does-not-examine). |
| `place_text` | `not_checked` | A text of the board, also in its title block, or a text variable of the project uses the git revision, the path of the board file, the name or description of the design variant (`${VARIANT}`), a time or a random number, for example `${VCSHASH}`, `${FILEPATH}` or `@{vcsbranch()}`. This value can be different in the private copy, so KiCad examines another text than that of the project. A name that is made of parts, such as `${VCS${X}}`, counts too. `count` is the number of these texts on the board. In a text variable of the project, a character that is written as a number, such as `\u0024`, counts too. Write the value as a usual text before the release. A dimension on a layer with checks counts too if KiCad calculates its text: the language of the user selects the decimal point or the comma, and with automatic units the KiCad editor uses the unit of the user. Write the value of the dimension and select a fixed unit, or put the dimension on a layer for documents, such as `Dwgs.User`. |
| `font_text` | `not_checked` | A visible text on the board uses a font of the computer, for example Arial, and not the font of KiCad. KiCad selects its shape with the language of the user, and with another font if this one is not installed. The German language, for example, makes the text "Tiefpassfilter" wider in some fonts. So another computer, or the export of the fabrication files, can give another board than the one that KiCad examined. `count` is the number of these texts. Use the font of KiCad, or convert the text to polygons. Texts on `F.Fab`, `B.Fab`, `Cmts.User`, `Dwgs.User`, `Eco1.User`, `Eco2.User` and the `User` layers do not count. |
| `variant_text` | `not_checked` | A design variant gives a field of a footprint another value, for example `Value` or `Reference`, and a text on a layer with checks can show it. KiCad examines only the default variant, but it can export the fabrication files of each one. `count` is the number of the footprints with such a variant and such a visible field, and of the visible texts with a variable, for example `${R2:VALUE}`. If the variants change only the reference, a visible reference and the text `${REFERENCE}` count. If they change only other fields, a visible reference and the text `${REFERENCE}` do not count. Copperline does not calculate which field a text shows, so each other variable counts. Hide the field, or put it on a layer for documents, such as `F.Fab`. A variant that only leaves out parts does not count. |
| `environment_variable` | `not_checked` | A text of the board or a text variable of the project uses a name that the project does not define, but that the environment of KiCad has, for example `${TEMP}`. KiCad then gives no `unresolved_variable` finding, and the text stays on the board as it is. The first word is sufficient for KiCad: the wrong text `${TEMP C}` also gives no finding if the environment has `TEMP`. `subject` is one of the names, and `count` is the number of the names. If more than 16 names of the environment are in the texts, the result is always `not_checked`, and `subject` can be empty. Copperline sets `TMPDIR`, `TMP`, `TEMP`, `LC_ALL`, `LANGUAGE` and the variables of KiCad for each check. The other names come from the shell of the user. Define the name in the project, or correct it. A definition counts only if its value has no `$`, `@` or backslash, because the value `${TEMP} C` for `TEMP` puts the name on the board again. The text after a backslash, such as `\${TEMP}`, always counts as such a text. |
| `library_missing` | `not_checked` | The project gives `lib_footprint_mismatch` the severity `error`, but KiCad did not find the library of a footprint, or `lib_footprint_issues` is ignored. KiCad then does not compare this footprint with its library. |
| `unknown_check` | `not_checked` | The report has a check that is not in the list of Copperline. |

`checks` puts each check of KiCad in one list:

| List | Meaning |
| --- | --- |
| `passed` | The check ran, the board has objects for it, and it found nothing. |
| `warned` | It has only findings that do not block a release. |
| `failed` | It has a finding that blocks a release. |
| `ignored` | The project gives it the severity `ignore`. |
| `no_objects` | The board has no object for it. |
| `no_rule` | KiCad does it only with a custom rule, and there is none. |
| `unproven` | It found nothing, and KiCad does not say if it examined an object. Examples are a text height, a length and a differential pair. The check is also here if the board has a slot or a footprint without a courtyard that KiCad leaves out, or if a rule gives a thermal gap, a spoke width or a track angle. |
| `not_checked` | Its list is cut, the canary did not fire, a stricter check is missing, or one of the problems above is about its limit. |

A check is mandatory if KiCad gives it the severity `error` by default. Some older projects, and some templates of KiCad, have the severity `ignore` for `npth_inside_courtyard` and `pth_inside_courtyard`. Give them the severity `error`, or the result is `fail`. The checks for a missing, extra or duplicate footprint and for a different net or symbol are mandatory too. A finding of a mandatory check blocks a release with each severity. A check that Copperline does not know is mandatory.

## The canary

One wrong word in the custom rules file disables the rules, and KiCad gives no message. The exit code is 0. KiCad compiles the rules in their order and stops at the first wrong one, so some rules before it stay active.

Copperline gives KiCad a copy of the board with one more footprint and a copy of the rules with one more rule. The footprint has no pad and no shape. The rule is an assertion that is false for this footprint only, and it is the **last** rule. If KiCad reports it, KiCad compiled all rules before it.

KiCad does not stop at an error in an assertion, for example a single number without a unit. The assertion is then true for each object. So Copperline also writes each assertion as the condition of a rule without an effect, before the canary. KiCad stops at an error in a condition, and the canary does not fire.

KiCad reads the rules in the character set of its locale. With the locale `C`, it leaves out a condition or an assertion with a character that is not ASCII, for example in the net name `GND_µC`, and gives no message. So Copperline starts this check with a UTF-8 locale: `en_US.UTF-8` on macOS and `C.UTF-8` on other systems. The assertion of the canary also has characters of three scripts. If KiCad cannot read them, the canary does not fire, and the result is `rules_not_loaded`.

The footprint is not in the schematic, so KiCad must also report it as an extra footprint. Without this finding, KiCad did not compare the board with the schematic. KiCad writes an empty list and no error when it cannot read the schematic.

The findings of the canary are not in the result. A board or a rules file that already uses the name `copperline_canary` or its UUID is refused with `canary_name_used`.

The canary does not show that a rule matches the objects that its author had in mind. A condition with a wrong net class name is correct for KiCad and matches nothing. The same is true for a wrong value.

## Strictest limit

KiCad applies the last rule that matches. A general rule after a specific rule hides the stricter limit. A custom rule also hides the limits of the net classes and of the board settings. The local clearance of a pad or a footprint hides all of these except the minimum of the board settings. A rule with the severity `ignore` leaves no mark in the report.

Copperline does up to three checks and joins their findings:

| Check | Board | Rules | When |
| --- | --- | --- | --- |
| `as_saved` | The canary copy. KiCad fills all zones again and saves the copy. | The user's file and the canary | Always |
| `board_limits` | The saved copy without local clearances, and with a copy of each filled area | The user's rules without their limits | The rules have a limit or hide a violation, the board has a local clearance, it has two or more filled areas, or the gap or another value of a net class can replace a stricter one |
| `strictest` | The same board | The limits in order, with the strictest last, and no severity that hides | A later limit is weaker, a rule hides a violation, or both a custom limit and one of the other two causes are present |

A finding that is not in the first check is `hidden`. It blocks a release in the same way as each other finding. A finding that is a warning in the first check and an error in a stricter one is `hidden` too.

The board of the stricter checks has two differences from the saved one, and some conditions can then have another result: it has no local clearances, and the copy of a filled area has the UUID and the copper of its zone. If something can hide the limit of such a rule, Copperline reports `rule_order`:

| The condition uses | If the board has |
| --- | --- |
| `Clearance_Override` | A local clearance of a pad or a footprint |
| `memberOfGroup`, `memberOf`, `fromTo`, or the UUID of a rule area or zone, for example in `intersectsArea` | A filled area |

A limit can be hidden by a later weaker rule for the same constraint and by a severity that hides. A local clearance can hide each limit for `clearance` and `hole_clearance`. Put the strictest rule last, or use a condition on the nets or on the name of an area.

A clearance rule can also hide a short. KiCad reports crossing tracks and shorts only if the clearance of the two objects is above 0 and its rule does not have the severity `ignore`.

KiCad compares the filled areas of two zones only if the rectangles around them have a common part. The second board has a copper polygon with the shape, the net and the UUID of each filled area on copper, so KiCad compares them. This finds two fills that are too near each other because a weak rule was active when KiCad filled them.

KiCad uses the track width, via size and drill of a net class only as defaults. They are limits only if a custom rule gives them. The size of a microvia in a net class is a limit without a custom rule.

A net can have two or more net classes. KiCad then uses each value of the class with the highest priority, also if the value of another class is stricter. If a class can hide a stricter value of another one, the rules file `board_limits` has an assertion that finds each object with these two classes. Copperline then reports `class_priority`, so the person can change the priorities. The same is true for two classes with different tuning profiles: KiCad uses only one profile for a net. The assertion compares two classes at a time, so a net with three classes can get `class_priority` although KiCad uses the strictest value.

KiCad takes each two nets as a differential pair if their names differ only in `+` and `-`, or in `P` and `N`, at the end or before a last part of only digits and `_`. This includes two supply rails such as `V+` and `V-`. If the gap of their class is below its clearance, KiCad uses the gap as the clearance between them. Copperline accepts this only if a person gave the class its own gap, with another value than that of the class `Default`. The gap of the class `Default` itself is not a decision, because KiCad writes 0.25 mm in each new project. A class that only the schematic names, and the project does not have, gets the two values of the class `Default`. In each other case, an assertion in `board_limits` finds the pairs, and Copperline reports `pair_clearance`.

The two nets of such a pair can also have different net classes. KiCad then uses the gap of one class for the pair, although the class of the other net can have a larger clearance. The gap of a class is a decision for this class only. So the rules file `board_limits` has clearance rules for a pair with two different classes, and a distance below the larger clearance is `hidden`.

KiCad takes a missing clearance, gap or microvia diameter of the class `Default` as 0, not as its usual value.

The width in a tuning profile is a limit only if the severity of `tuning_profile_track_geometries` is not `ignore`. With `ignore`, KiCad does not check the width of the class at all, also not the minimum of the board. The same is true for the clearance in a differential pair of the class.

KiCad examines the objects of one rule as a group for `length`, `skew`, `via_count` and `diff_pair_uncoupled`. It uses only the last rule that matches an object, and only the limits in this rule. So a second rule can take an object out of the group of the first one, also when its limit is stricter. Copperline reports `rule_order` if the file has two rules for one of these constraints.

For some constraints KiCad examines one place only and uses the rule of this place. A stricter rule for another place then shows no violation, also if it is the only rule. Copperline reports `rule_order` if a rule has more than this:

| Constraint | KiCad | Permitted condition | `(layer ...)` |
| --- | --- | --- | --- |
| `diff_pair_gap`, `diff_pair_uncoupled` | Uses the limit of one track for all tracks of the pair | `NetClass`, `hasNetclass`, `hasExactNetclass`, `inDiffPair`, each only for `A` | No |
| `creepage` | Examines only the shortest path between two nets on each layer | The same, and `NetName` | Yes |
| `connection_width` | Uses the first two objects near the narrow place, also those of another net | None | Yes |

KiCad also gives some rules less than their condition needs. The comparison is then false, and KiCad does not use the rule and gives no message. Copperline reports `rule_order` for these conditions:

| The condition uses | Constraints |
| --- | --- |
| The second object, `B` or `AB` | `track_width`, `track_segment_length`, `hole_size`, `annular_width`, `via_diameter`, `via_dangling`, `text_height`, `text_thickness`, `length`, `skew`, `via_count`, `diff_pair_gap`, `diff_pair_uncoupled`, `bridged_mask`, `disallow`, `assertion` |
| The layer, `L` | `edge_clearance`, `hole_size`, `hole_to_hole`, `courtyard_clearance`, `silk_clearance`, `annular_width`, `via_diameter`, `via_dangling`, `via_count`, `disallow`, `assertion` |

An assertion must not use `B`, `AB` or `L` in its own expression, for the same reason.

KiCad calculates `||` before `&&`. So `X && Y || Z` is `X && (Y || Z)` for KiCad, and a rule for two cases can match nothing. Write `(X && Y) || Z`. KiCad accepts other expressions too that have another meaning than they have for a reader. Copperline reports `rule_order` for a condition or an assertion with one of these:

| Expression | KiCad | Write |
| --- | --- | --- |
| `&&` and `\|\|` without brackets between them | Calculates `\|\|` first | `(X && Y) \|\| Z` |
| A calculation with `+`, `-`, `*` or `/` | `1/2 mm` and `1/2` are 0, and `1.5 - 1mm` is below 0 | `0.5mm` |
| `<`, `<=`, `>` or `>=` with a text in quotes | `'0.5mm'` is 0 | `0.5mm` |
| `!` before a comparison without brackets | `!A.Width < 1mm` compares the result of `!A.Width` | `!(A.Width < 1mm)` |

Copperline does not know which properties are lengths. KiCad accepts a comparison of a width with an angle, with a net name, or with `!= '0.5mm'`, and Copperline does not report it.

The list `(layer ...)` of a rule has no effect for some layers, and KiCad gives no message. Copperline reports `rule_order` for each list that is not permitted:

| Constraint | KiCad | Permitted list |
| --- | --- | --- |
| `annular_width`, `via_diameter` | Examines a usual via or pad on `F.Cu` only | `outer`, `"F.Cu"` |
| `courtyard_clearance` | Examines the two courtyards as `F.Cu` and `B.Cu` | `outer`, `"F.Cu"` |
| `silk_clearance` | Uses the layer of the object near the silkscreen, not that of the silkscreen | `outer`, `"F.Cu"` |
| `via_dangling`, `via_count` | Uses only the first layer of a via | None |

KiCad does not use the list for `edge_clearance`, `hole_size` and `hole_to_hole`: such a rule counts for all layers if the board has one of the layers in the list. The result can then have a false `hidden` violation, for example with 0.5 mm for `inner` and 0.2 mm for `outer`. A violation is never missing for this reason.

KiCad does not use these limits at all, so Copperline reports `rule_order` for them:

- `solder_mask_sliver`.
- A `max` for `clearance`, `creepage`, `hole_clearance`, `edge_clearance`, `hole_to_hole`, `courtyard_clearance`, `silk_clearance`, `connection_width`, `physical_clearance` or `physical_hole_clearance`. The same is true for a rule of these types without a `min`.
- A `min` for `diff_pair_uncoupled`, or a rule of this type without a `max`.

KiCad looks for the board edge near the silkscreen only up to the largest edge clearance of the rules and the board. Copperline reports `rule_order` for `silk_clearance` if a rule or the board has a larger minimum for the silkscreen. If a rule for `silk_clearance` hides the minimum of the board, only the edge clearance of the board counts. Give the edge clearance of the board the same value.

The same is true for the value of a limit. Copperline reports `rule_order` for each `min` or `max` that is not one number with a unit and at most six decimals. Write the result, for example `0.5mm`.

KiCad compares a limit in `ps` or `fs` with the delay of the net. This delay is 0 without a tuning profile, so a maximum has no effect. Copperline does not calculate the delay and reports `rule_order` for each limit with a time. Use a length in `mm`.

Copperline does not read a condition with a backslash and takes it for one that uses all of these.

A tuning profile for differential pairs has one gap for each layer, so a net class with a profile in a project with such a profile also gets `rule_order` for `diff_pair_gap`. The differential pair gap of a net class is only a preferred value. The limit without a custom rule is the minimum clearance of the board.

## What KiCad does not examine

KiCad leaves out some objects and gives no message. We measured this with KiCad 10.0.9. The list has the cases that we found, and it can be incomplete: Copperline proves that the checks of KiCad ran with the correct limits, not that KiCad examines each object.

| Object | Check | Result of Copperline |
| --- | --- | --- |
| A plated pad with other sizes on other layers: KiCad uses the size on the front | `annular_width` | `not_examined` |
| A plated pad or a via with a hole that is not in its copper, for example a slot that is longer than its pad, or a via with less copper on an inner layer: KiCad takes the width of the ring without its sign. For a pad with a custom shape, only the anchor counts as copper. A trapezoid and a pad with a chamfer always count | `annular_width` | `not_examined` |
| A plated pad in a larger pad with the same number, for example a thermal via in the exposed pad of a chip: KiCad measures the ring only on the front, together with the larger pad | `annular_width` | Not reported |
| A hole without plating (`np_thru_hole`) that has a ring of copper | `annular_width` | Not reported |
| A plated pad or a via that possibly has no ring on the front: the unused rings are removed and not kept on the end layers, or the via does not start on `F.Cu`. KiCad then measures from the hole, not from the rings on the other layers | `copper_edge_clearance` | `not_examined` |
| A hole without plating that is on no copper layer, for example `*.Mask` only. KiCad finds a track or a via near it, but not each pad or zone | `hole_clearance`, also with a rule for `physical_hole_clearance`. `items_not_allowed`, if a rule area forbids pads or a rule has `disallow` | `not_examined` |
| A blind, buried or microvia in a rule area that forbids vias by its settings. A rule for `disallow via` with `intersectsArea` finds it | `items_not_allowed` | `not_examined` |
| A via, if the board has two vias without a common layer. KiCad stops its search at the first via that has no common layer | `hole_to_hole`, `holes_co_located` | `unproven` |
| The angle of two tracks at a T junction or a crossing: KiCad can read 30 degrees as 60 degrees, and the opposite. It does not examine an arc, or two ends with a small gap | `track_angle` | `unproven` |
| Text, a table or a dimension on copper near or on the hole of a pad | `hole_clearance` | Not reported |
| The second drill of a hole: a counterbore, a countersink or a backdrill | `hole_clearance` | Not reported |
| A hole without plating near the board edge | `copper_edge_clearance` | Not reported |
| A line on the layer `Margin`, with a rule for `physical_clearance` | `clearance` | Not reported |
| A line, an arc or another graphic on copper, also with a net | `track_width` | Not reported |
| A zone on a solder mask layer, and the opening of a hole without plating | `solder_mask_bridge` | Not reported |
| Two graphics on the silkscreen, both of the board or both of one footprint | `silk_overlap` | Not reported |
| A text box on copper near a pad or a graphic | `clearance`, `shorting_items` | `not_examined` for `clearance` |
| Copper near an opening of the solder mask, if an opening is larger than its copper and the clearance from the mask to copper is more than this difference plus the minimum width of a web | `solder_mask_bridge` | `not_examined` |
| Two objects that both have an opening of the solder mask, for example two pads: KiCad compares them with the minimum width of a web, not with the clearance from the mask to copper | `solder_mask_bridge` | Not reported |
| The thermal gap and the spoke width in a filled zone, see [Values that KiCad does not check](#values-that-kicad-does-not-check) | `starved_thermal` | `unproven` with a rule for one of them |
| Silkscreen on an opening but not on the copper of its pad, if the minimum width of a web is 0 | `silk_over_copper`, also with a rule for `silk_clearance` | Not reported |
| A pad with an oval hole (a slot) | `hole_to_hole`, `holes_co_located` | `unproven` |
| A footprint without a courtyard | `courtyards_overlap`, `pth_inside_courtyard`, `npth_inside_courtyard`, also with a rule for `courtyard_clearance` | `unproven` |
| A footprint without a courtyard in a rule area that forbids footprints, by its settings or by a rule for `disallow footprint` with `intersectsArea` | `items_not_allowed` | `unproven` |
| Two objects of the same net, or two objects without a net, also with a rule that has `A.NetName == B.NetName` | `clearance`, `hole_clearance`. To examine them, use a rule for `physical_clearance` or `physical_hole_clearance`, for two zones with a condition on the nets. | Not reported |
| Two parts of the filled area of one zone, with a rule that has a condition on `B` | `clearance`, for a rule for `physical_clearance` | Not reported |
| A narrow part of copper that is shorter than the limit. On our board KiCad found a neck of 0.4 mm x 4 mm with a limit of 3 mm, not of 5 mm | `connection_width` | `unproven` |
| Two microvias | `hole_to_hole`, `holes_co_located` | Not reported |
| A footprint with the attribute "Not in schematic" (`board_only`) | `extra_footprint`, `duplicate_footprints` | Not reported |
| A pad with the property for an edge connector | `copper_edge_clearance` | Not reported |
| A pad with the property for a heatsink | `pth_inside_courtyard`, `npth_inside_courtyard` | Not reported |
| A dimension with a rule for `disallow text` or `disallow graphic` | `items_not_allowed` | Not reported |

A custom rule does not turn on a check that has the severity `ignore` in the project. The check is then in the list `ignored`.

Many boards have slots and footprints without a courtyard, so `unproven` does not change the verdict. KiCad ignores a missing courtyard by default. To examine all footprints, give `missing_courtyard` the severity `error` and add the courtyards.

## Values that KiCad does not check

KiCad uses the constraints in this table to make the filled zones and the openings of the board. They are settings, not limits: no check compares the result with the value, also if a rule writes it as `min`. So `pass` does not say that the board has these values, and Copperline does not compare two of these rules.

| Constraint | What can replace the value of a rule |
| --- | --- |
| `thermal_relief_gap`, `thermal_spoke_width`, `zone_connection` | The value of the pad, or a later rule. A spoke is also not wider than its pad. |
| `solder_mask_expansion`, `solder_paste_abs_margin`, `solder_paste_rel_margin` | The value of the object or its footprint, or a later rule |

KiCad checks only the number of the spokes of a pad, with `starved_thermal`. If the current needs a minimum width of a spoke, measure the filled copper.

## Limits of the lists

KiCad 10 keeps at most 199 findings of each check, and 499 for `clearance` and `unconnected_items`. It gives no message when it cuts a list. A list with this length is `not_checked`, also if the board has exactly this number of violations. Its findings stay in the result. When the list of the first check is cut, `hidden` means only that this list does not have the finding, and there is no `violations` or `hidden` problem for the check. The canary and the excluded findings count for the length.

## Comparison with an earlier state

A comparison uses the check and the UUIDs of the objects, not the number of findings. A zone and the copy of its filled area count as one object.

| `change` | Meaning |
| --- | --- |
| `same` | The same check, objects and text. |
| `changed` | The same check and objects with another text, for example another distance. |
| `new` | Not in the earlier state. |
| `resolved` | Only in the earlier state. The list `earlier_findings` has it. |
| `unknown` | One of the two lists is not complete, so the change is not known. |

A finding without objects, such as a missing footprint, compares by its text. A teardrop has no UUID in the board file. It compares by its text and position.

`authorizes_release` is always `false`. A violation that was there before is still a violation.

## Original files

Copperline opens the files of the project for reading only, and writes the copies to another directory. KiCad saves only a copy. The tests compare the hashes of all project files before and after each proof.

Copperline looks for the sheets again in the private copy, because KiCad gives no message for a missing sheet file. After the checks of a board, it reads each file of its project again. If a sheet is missing or a file changed, or if a rules file or a library table appeared, the proof ends with `project_changed`. A result is never for a mix of two states. With `--baseline`, the checks of the earlier state come first. A later change of its files is not found, but their SHA-256 is not in the result, and they have an effect on the comparison only.

## Budgets

| Item | Limit |
| --- | --- |
| Findings in one report | 16,384 |
| Objects of all findings in one report | 65,536 |
| Report file | 32 MiB |
| Project file | 64 KiB |
| Library table | 256 KiB |
| Sheets | 256 |
| Checks in a report that Copperline does not know | 16 |
| Rules file | 1 MiB, 4,096 rules and 8,192 constraints |

A larger input is refused with `limit_exceeded`. A report is refused with the category `external_tool_failure` if it is for another board or KiCad release, does not use millimetres, does not have all severities, ends early, or has a member that Copperline does not know.

## Evidence

The tests ran with KiCad 10.0.9 on Linux on 2026-12-23. The use of custom rules in the list of checks comes from the source of this release.

| Requirement | Test |
| --- | --- |
| C6: rules are really on | `installed_board_proof_rules_loaded`, `unit_board_proof` |
| B2: another violation, the same number | `installed_board_proof_same_count` |
| B5: one misspelled constraint | `installed_board_proof_broken_rules` |
| B6: an ignored check and an exclusion | `installed_board_proof_ignored` |
| L1: the strictest limit | `installed_board_proof_strictest_limit`, `installed_board_proof_hidden_limits`, `installed_board_proof_changed_board`, `installed_board_proof_hidden_shorts`, `installed_board_proof_other_limits`, `installed_board_proof_one_place`, `installed_board_proof_project_limits` |
| Objects that KiCad does not examine | `installed_board_proof_not_examined`, `installed_board_proof_left_out`, `unit_board_proof` |
| L2: 700 violations of one check, and both long lists | `installed_board_proof_cut_list` |
| The command gives the same result as the steps of the test script | `installed_board_proof_command` |
| Private copies outside the libraries of each KiCad | `installed_board_proof_libraries`, with a program in place of KiCad |
| Errors of KiCad, changed files and wrong inputs of the command | `installed_board_proof`, `installed_board_proof_inputs` and `installed_board_proof_stop`, with a program in place of KiCad |

`unit_board_proof` uses written reports and needs no KiCad. It also reads reports, rules and boards with damaged bytes.

We also ran the command one time on each project of the other real KiCad tests. The results were equal, except for the open connections that [Known limits](#known-limits) explains. We ran the proof by hand on demonstration boards of KiCad. The stricter checks gave no false finding. They found three hidden violations on `pic_programmer`: a jumper has a local clearance below that of its net class.

## Known limits

- The proof does not replace a check of the manufacturer's limits or a measurement of the filled copper.
- Copperline does not change a rule condition, so a rule with a wrong name or value, which matches nothing, stays invisible.
- The minimum clearance of the silkscreen in the board settings is only for two silkscreen objects and for the board edge in KiCad. A clearance to copper needs a custom rule. The rule also counts for an opening of the solder mask, but KiCad measures from the opening only if the minimum width of a web is above 0.
- The copied areas have no UUID of their own for a teardrop, so `objects` has `null` for it.
- A board with two rules for `length`, `skew`, `via_count` or `diff_pair_uncoupled` cannot get `pass` yet, also if the rules are for different nets. Copperline cannot prove that no object matches both conditions.
- A knockout text in a filled copper zone gives a false `hidden` violation of `shorting_items`, and a rule for `physical_clearance` that has only `A` in its condition can give a false one inside a zone. The same is true for a rule for `edge_clearance` that leaves out zones, such as `A.Type != 'Zone'`; write the types that it is for, such as `A.Type == 'Track'`. The cause is the copy of the filled area. A rule area that forbids copper pours and is also in `intersectsArea` of a clearance rule can give a false `hidden` violation of `items_not_allowed`. The result is then `fail`, never a false `pass`.
- The two nets of a differential pair must have the same net classes. If they do not, KiCad can use the limit of a `diff_pair_gap` rule for the other net. Copperline does not find this.
- Two objects of the user must not have the same UUID. A hidden violation between them is not found, because Copperline takes it for a finding between a filled area and its copy.
- When two objects of a net are at the same place, KiCad can name a different one of them in each run for a missing connection. The comparison then shows one `new` and one `resolved` finding for a board without a change.
- A design can permit a violation, and KiCad then reports nothing: the footprint attribute `allow_soldermask_bridges`, the same setting of the board for all footprints, a net tie, or a castellated pad. Copperline does not report these permissions.
- The gap that a person gave to a net class or to a tuning profile is the clearance between the tracks of its pairs, also if it is smaller than the clearance of the class.
- A comparison such as `A.Net_Class == 'HV'` can match nothing: the property has all classes of the net in one text, for example `HV,Default`. Write `A.NetClass == 'HV'` or `A.hasNetclass('HV')`.
- For a board, KiCad reads the net classes of a net from the project file only. If a schematic gives a net a class, but the project was not saved after that, the limits of this class are not in the proof.
- A custom rule for a layer for documents, such as `User.1`, can examine a text in a font of the computer or a dimension. Copperline does not report this text as `font_text`, and a dimension on such a layer not as `place_text`.
- A text with the date, such as `${CURRENT_DATE}` or `@{today()}`, has the value of the day of the proof. Its shape is different on another day, so do the proof again on the day of the export.
- Copperline does not use the file `kicad_advanced` of the user. The proof uses the default values of these settings, for example of `DRCEpsilon`.
- KiCad has its own names for directories, such as `${KIPRJMOD}`, `${KICAD10_3DMODEL_DIR}` and `${KICAD10_SYMBOL_DIR}`. A text on the board with such a name stays as it is, and KiCad gives no finding for it, also in the project itself. Copperline does not find it either.
- A field of the schematic can have the git revision too. The private copy then has another value, and the comparison can give a false `footprint_symbol_mismatch` violation. The result is then `fail`, never a false `pass`.
- An assertion without a condition is also false for the two hidden fields of the test footprint. KiCad does not name the object of such a finding, so the number of these violations is then two too high.
- KiCad does not say that it examined a pair, so these checks are `unproven`.
- The proof is for the board after KiCad filled its zones again. The result does not say if the saved filled areas of the user are different. That check is part of the export. The local setting to show the prototype of a hatched zone as a solid zone has no effect on the proof.
- KiCad gives a track without a connection to a pad the net of the copper that it touches. It reports such a track as `track_dangling`, not as a short.
- The MCP server does not catch a signal, so a private copy of the project can stay. Close the input of the server and wait for its end.
- Windows and macOS are not tested with a real KiCad.
