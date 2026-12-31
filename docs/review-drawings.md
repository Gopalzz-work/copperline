# Review drawings

`copperline generate review` makes a package that helps a person to review a KiCad 10 schematic. It has a drawing of each sheet, a pin index, connector tables and separate lists of the electrical findings and the drawing findings. It does not change the project.

**The package is a draft. It is not an approval.** A clear drawing can show a wrong circuit. A person must trace the signals and approve the circuit.

```sh
copperline generate review <project> --output <new-directory> [--facts <review-facts.json>]
```

The command uses the toolchain discovery and the machine settings of [the inspection CLI](inspect-cli.md). KiCad runs on a private copy. The output must be a new directory outside the project.

| Exit | Meaning |
| ---: | --- |
| 0 | The review is complete, and there is no electrical error and no drawing error. Warnings can be there. |
| 1 | Internal error or output error. |
| 2 | Invalid input, for example a damaged sheet or an output that exists. |
| 3 | An electrical error, a drawing error, or a review that is not complete. The package is there. |
| 4 | A sheet or a project that is outside the supported scope, for example an unsupported file format. |
| 5, 6, 7 | Failure of `kicad-cli`, timeout, or missing or unsupported installation, before the package is there. |

## Package

| File | Content |
| --- | --- |
| `index.html` | The results, the sheets, the findings, the open pins, the unfitted parts, the connector tables, the pin index and the nets. Open this file first. |
| `sheets/sheet-NN.html` | One sheet with links to the other sheets. A child sheet on the drawing is a link too. The marks show the findings. A switch hides the marks. |
| `drawings/sheet-NN.svg` | The drawing from KiCad in black on white, with a draft mark in the margin. Copperline does not change the drawing. |
| `drawings.json` | The same content for a program, with the schema `copperline.review-drawings.v1` |

The pages have no script and load nothing from a network. The same input with the same KiCad build gives the same bytes. If nets have names that conflict, KiCad can write another netlist or another order of its findings in a new run, and the review follows it.

## Results

The electrical result and the drawing result are separate. The result of the review is the worst one of the two. There is no score, so a clear drawing cannot hide an electrical error.

| Result | Meaning |
| --- | --- |
| `errors` | At least one error |
| `incomplete` | A part of the review has no result. `problem` or `unfitted_problem` gives the reason. |
| `no_errors` | The review is complete and has no error |
| `warnings`, `no_findings` | Results of the drawing part only |

**Electrical part.** The netlist and the rules check come from KiCad. The package shows the errors, the warnings and the excluded findings of KiCad, the open pins and the unfitted parts in separate lists. An open pin has no other pin on its net and no no-connect mark. The pins of a symbol that are at one place and go to no other pin are open too, although KiCad gives them one net. If a label or a power symbol gives a name to the net of an open pin, the list has the name. `drawings.json` has the identifier of each object in a finding of KiCad. KiCad can list a finding under the sheet above its object. The package puts the mark on the sheet that has the object. If more than one page uses the file and KiCad does not say which use it is, the finding is on each of these pages.

The netlist of KiCad has the attributes of one unit of a part only. If "do not populate" is not the same on all units of a part, it depends on KiCad if the part is fitted. The electrical result is then `incomplete`, or `errors` if there is an error. `unfitted_problem` has the reason `unit_attributes_differ`, `unit_difference_count` has the number of differences, and `unit_differences` lists a maximum of 511 of them. The state is that of the symbol and of the sheets above it. A rule area with "do not populate" on a sheet with a unit of such a part gives `rule_area_units`, because Copperline cannot find which units are in the area. A unit that the sheet files do not have gives `unit_not_found`. The other attributes do not change which parts are fitted, and only `check schematic` compares them.

An ignored rule hides its findings. The package lists all rules that KiCad ignores. If the project turns off a rule that KiCad has on in a new project, the review is not complete: the electrical result is `incomplete` with `rules_turned_off`, or `errors` if there is an error.

**Drawing part.** An error can make a person read another circuit. A warning makes the drawing hard to read.

| Rule | Severity | Finding |
| --- | --- | --- |
| `broken_sheet_link` | error | The file of a child sheet is missing. KiCad draws an empty sheet and gives no error. |
| `sheet_pin_without_port`, `port_without_sheet_pin` | error | A pin of a child sheet and the ports of its file do not agree |
| `broken_page_link` | error | A text has a link to a page that is not there |
| `repeated_reference` | error | Two components have the same reference. The rules check of KiCad does not report it. |
| `no_reference` | error | A component has no number in its reference, or its reference ends with `?` |
| `looks_connected` | error | An end that KiCad does not connect: a wire end, a pin or a bus entry on the middle of a wire without a dot, a wire end or a pin on a bus without a bus entry, or a bus end on the middle of a bus without a dot. KiCad connects a pin of a child sheet to the middle of a wire, so that is no finding. If two wires or two buses cross there, or if a wire ends there, the order of the objects in the file decides which wires KiCad connects, so that is a finding. |
| `looks_separate` | error | Two wires or two buses cross without a dot, but KiCad connects them, because a label or a directive is at the crossing |
| `false_junction` | error | A dot has fewer than three branches |
| `near_miss` | error | A wire end, a bus end or a no-connect mark touches nothing, and another object is one grid step away or less. A gap between two wires gives one finding for each end. A pin alone gives no such finding, because it is in the list of open pins. |
| `stale_index`, `unreadable_index` | error | A pin index on a sheet does not agree with the netlist, or cannot be compared with it |
| `fact_conflict`, `fact_without_object` | error | The facts file does not agree with the netlist or with itself |
| `missing_dot` | warning | Three or more ends meet without a dot, or an end is on the middle of a wire at the place of a label or a directive. KiCad connects them. |
| `four_way_junction` | warning | Four or more branches meet at one dot |
| `off_grid`, `slanted_wire` | warning | An object is not on the grid of 1.27 mm, or a wire is not horizontal or vertical |
| `text_overlap`, `text_on_symbol`, `wire_through_text` | warning | A text touches another text, a symbol or a wire |
| `title_block_covered`, `off_page` | warning | An object is in the space of the title block or outside the frame of the KiCad drawing sheet |
| `small_text` | warning | The smallest text is below 1.27 mm at the print size |
| `own_colour`, `picture` | warning | An object has its own colour, or a picture that Copperline cannot check |
| `unknown_paper` | warning | Copperline does not know the size of the paper. The frame, the title block and the print size are not checked, and the drawing has no marks. |

The print size is the paper of the sheet, or `print_paper` of the facts file. For example, an A3 sheet on A4 paper makes a text of 1.27 mm only 0.90 mm high. `drawings_are_black_and_white` comes from the colours in the drawings of KiCad. It is `null` if a drawing is missing.

A project can have only a part of its results. If a sheet file is missing, or if two components have one reference, the netlist is not a result. The package then says `incomplete` and has the drawings that KiCad can make. Without a netlist, the number of unknown connector facts is not known, and `drawings.json` has `null` for it.

## Connectors and facts

KiCad does not have all facts that a person needs at a connector. A facts file adds them. Each fact that nobody stated is `UNKNOWN` in the tables. Copperline does not guess it.

```json
{
  "schema": "copperline.review-facts.v1",
  "print_paper": "A4",
  "connectors": [
    {
      "reference": "J1",
      "view": "Front view of the plug, cable side",
      "mate": "Housing, 2 positions",
      "source": "Harness drawing 12",
      "pins": [
        {"pin": "1", "net": "VIN", "socket": "A1", "harness": "W1, red",
         "destination": "Battery fuse F2", "range": "9 V to 16 V",
         "test_point": "TP1", "source": "Test record 3", "status": "verified"},
        {"pin": "2", "socket": "A2", "status": "disputed",
         "dispute": "The harness drawing says A3"}
      ]
    }
  ],
  "nets": [{"net": "V5", "range": "4.75 V to 5.25 V", "source": "REQ-2"}]
}
```

| Member | Content |
| --- | --- |
| `print_paper` | Optional. A paper name of KiCad: `A5` through `A0`, `A` through `E`, `USLetter`, `USLegal` or `USLedger` |
| `connectors[].view`, `mate` | The side from which a person sees the connector, and the part that mates with it |
| `pins[].pin` | The number of the pin in KiCad |
| `pins[].net` | Optional. Copperline compares it with the netlist. |
| `pins[].socket`, `harness`, `destination` | The position in the socket, the wire of the harness, and the other end of the wire |
| `pins[].range`, `nets[].range` | The operating range. Two statements about one net are an error, also with its short name and its full name. |
| `pins[].test_point` | A component on the same net. Without it, the table shows the first `TP` component on the net. |
| `pins[].status` | `stated` (default), `verified` (needs `source`) or `disputed` (needs `dispute`) |

An unknown member is an error. All values are text. A component with a reference such as `J1`, `P1`, `X1`, `CN1` or `CON1` has a connector table also without a facts file.

## Pin index and notes on the sheets

`copperline generate schematic` can print a pin index, engineering notes and the revision on a sheet. See [schematic layout](schematic-layout.md#pin-index) and [schematic overview](schematic-overview.md). The review compares each line of these tables with the netlist. An edit in KiCad that makes a line wrong gives `stale_index`. For a line with `power`, the review compares only the name of the net. KiCad can use the name of a higher sheet or of a global label for a net, so the review also follows the wires, the labels, the ports and the global names of all sheets. KiCad can keep two nets that have one name, for example when each of them also has another global name. The netlist decides: the review never takes two nets of the netlist as one. A line can have a name that the net has on the sheet of the index or on the sheet of the part, or its name in the netlist. If a label on the sheet of the index gives that name to another net, the line is a finding. With `other sheets`, it compares the pins that the line names, and it examines that each pin without a name is on another sheet and that at least one instance has such a pin. The review does not compare the column `Function`, because it comes from the part record, and the symbol can have another name for the pin.

## What the review does not check

- The table of paths and the notes on an overview are not compared with the netlist.
- The facts of a person are correct only if their source is correct.
- The areas of texts are estimates of the KiCad font. For a shape or a text box, only the frame, the title block, the colour and the page link are checked. The content of tables, rule areas and pictures is not checked.
- A symbol can have another unit in each use of a sheet. The review examines the pins and the body of all these units at once.
- KiCad writes one drawing file for two sheets if their names differ only in the case of a letter, in a slash and a hyphen, or in a backslash and an underscore. The review shows none of the two drawings and is `incomplete` with `drawing_name_shared`. Change one of the names.
- `TMPDIR`, `TMP` and `TEMP` must not name a directory in the project. The review is refused with `temporary_in_project`. They also must not name a directory in the [libraries of an installed KiCad](inspect-cli.md#commands-that-need-the-complete-search) (`invalid_destination`).
- The file name of a child sheet that is absolute, or has a backslash, an empty part, `.` or `..`, is refused with `path_escape`.
- If a sheet file has several uses and a pin index names a part that is not on that sheet or below it, the names are compared with the first use.
- For a wire without a pin, the netlist does not say which net it is. If such a wire has two names of different nets, or its name is on two nets, the check of a pin index can be wrong for that name.
- All sheet files together can have 262,144 names of nets, and all uses of the sheets together 1,048,576. A larger design is refused with `limit_exceeded`.
- A project with several top-level sheets is not supported. The review shows only the sheets below the main schematic and is `incomplete`.
- The rules check uses the severities, the exclusions and the pin conflict map of the project. A changed severity is not marked.
- The frame and the title block are those of the default drawing sheet of KiCad.
- It does not prove that the circuit works.

## Tracing exercise

The checks cannot say if a person understands a drawing. For each new drawing style, a person who did not make the drawing does this exercise with the drawings only:

1. Follow each named signal from its source to its end. Write each pin and each page.
2. Say what stops if one named input changes.
3. Mark each place where you were not sure.

A second person or a program compares the answers with the netlist in `drawings.json`. Record the digest of the package, the date, the time that the exercise took, each wrong answer and each unclear place. A wrong answer is a fault of the drawing until a review shows another reason.

The questions and the results are in the [exercise record](tracing-exercise.md).

## Tests

| Case | What it shows |
| --- | --- |
| `unit_drawings` | Each rule with a case that has the fault and a case that does not. Changes of a pin index, facts files, damaged files. |
| `installed_drawings` | The package, the refusals and each failure of KiCad with recorded answers. An error of KiCad stays an error when the drawing has no finding. |
| `installed_schematic_real_drawings` | Each kind of fault with the pinned KiCad 10. The netlist of KiCad shows that the ends of `looks_connected` and `near_miss` on a wire are not connected, and that the ends of `missing_dot` are. |
| `installed_schematic_real_overview`, `installed_schematic_real_detail`, `installed_schematic_real_numbers` | The generated drawings have no finding, also after a save by KiCad, with a slash in the name of a net and with pins at one place. A changed line of an index is stale. |
| `unit_schematic_random`, `unit_schematic_index` | The review finds no error in the sheets of each random design and of each long, continued or reused pin index |
| `fuzz_replay` | The modes `drawings-sheet` and `drawings-facts` |
