# Board pictures

Copperline draws a KiCad board as a PNG picture and gives the same facts as text. An agent that cannot see pictures can use the text alone.

| Question | Section |
| --- | --- |
| How do I make a picture? | [Command](#command) |
| How do I show one part, net, area or finding? | [Select a subject](#select-a-subject) |
| How do I find a place on the picture? | [Read the picture](#read-the-picture) |
| What does the text contain? | [Text](#text) |
| Is the picture the same on each computer? | [The same picture each time](#the-same-picture-each-time) |
| What is not on the picture? | [Limits](#limits) |

## Command

```text
copperline inspect view <board.kicad_pcb> [--output <NEW.png>]
    [--part <REF> | --net <NAME> | --area <X,Y,WIDTH,HEIGHT> | --object <UUID> ...]
    [--note <TEXT>] [--layers <LIST>] [--side top|bottom]
    [--size <PIXELS>] [--line <NUMBER>]
```

The command does not need a KiCad installation. It writes one JSON document with the schema `copperline.board-view.v1`. It never changes the board and never replaces an existing file. Without `--output` it writes no picture, only the text.

| Option | Meaning | Default |
| --- | --- | --- |
| `--layers` | Names of copper layers with commas, for example `F.Cu,In1.Cu` | All copper layers |
| `--side` | The side that is drawn over the other layers | The side of the part, otherwise top |
| `--size` | The longest side of the picture, from 400 to 1280 pixels | 1024 |
| `--line` | The first line of the text | 1 |

A picture of 1024 × 1024 pixels costs an agent about 1,400 tokens. A page of text is at most 4,096 bytes, or about 1,500 tokens.

## Select a subject

| Subject | Option | Picture |
| --- | --- | --- |
| Board | none | The complete board |
| Part | `--part U3` | The part and the space around it, with a yellow frame |
| Net | `--net /Power/VDD` | All objects of the net. Other objects are dim |
| Area | `--area 100,80,20,15` | This area, in millimetres. The first two numbers are its left and top position |
| Finding | `--object <UUID>`, up to 16 times, and `--note` | The objects of the finding, with frames. Other objects are dim. The note is on the picture and in the text |

A finding from KiCad or Copperline names its objects by UUID. Use its message as the note.

## Read the picture

- The rulers on the left and at the bottom are in millimetres. y goes down, as in KiCad.
- The first lines of the text give the exact board position of each pixel.
- The bottom side is seen through the board from the top. Nothing is mirrored, so a position is the same on both sides.
- A white name is a part or a pin. A green name is a net. A line connects a name to its object when there is no space near it.
- When a name has no space, it is not on the picture. The text gives the number of missing names. Select a smaller area to see them.
- The legend at the bottom gives the colour of each copper layer.

The letters always have the same size in pixels, also on a full board, and two names never cover each other. That is why a picture of a full board does not show each pin.

## Text

The text describes the area of the picture: the position of a pixel, the subject, the numbers of objects, the parts with their pins, the nets, tracks, vias, zones and texts. The subject comes first. Positions are in millimetres.

One reply contains one page. `next_line` is the number for `--line` to get the next page, or `null` on the last page. `total_lines` is the number of lines on all pages.

The text names what the picture does not show, for example a zone that KiCad has not filled, or a board without an outline.

## The same picture each time

The same board and request give the same bytes on each operating system and processor. The drawing uses whole numbers. The few steps with floating-point numbers have one operation in each statement, so that a compiler cannot join two of them. The letters are part of Copperline, so the picture does not depend on an installed font.

`installed_view` compares the hash of its pictures with recorded values. If a change in the drawing is intentional, look at the new pictures and then record the new hashes.

## Limits

- The picture shows no letters of board texts, dimensions, tables or images. The text gives the texts with their positions, and the number of other objects on a copper layer.
- A thin track is at least one pixel wide on the picture. Use the text for a width or a distance.
- Fill the zones in KiCad first. Without that, only the outline of a zone is visible.
- A picture is not a check. A rule check decides if a board is correct.
- A PNG file is at most 3 MiB.
