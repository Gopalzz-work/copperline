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
    [--size <PIXELS>] [--line <NUMBER>] [--picture]
```

The command does not need a KiCad installation. It writes one JSON document with the schema `copperline.board-view.v1`. It never changes the board and never replaces an existing file. Without `--output` it writes only the text, and `picture` is `null` in the reply. The picture file is the last step, so there is no file after an error. If the computer stops during that step, a part of the new file can remain: delete it.

| Option | Meaning | Default |
| --- | --- | --- |
| `--layers` | Names of copper layers with commas, for example `F.Cu,In1.Cu` | All copper layers |
| `--side` | The side that is drawn over the other layers | The side of the part, otherwise top |
| `--size` | The longest side of the picture, from 400 to 1280 pixels | 1024 |
| `--line` | The first line of the text | 1 |
| `--picture` | Draw the picture without a file, and give its size and hash in the reply | Off |

An agent uses the tool [`view_board`](mcp-server.md#board-tools). With `picture` set to `true`, the reply also has the picture, so no file is necessary.

A picture of 1024 × 1024 pixels costs an agent about 1,400 tokens. A page of text is at most 2,400 bytes, or about 1,200 tokens.

## Select a subject

| Subject | Option | Picture |
| --- | --- | --- |
| Board | none | The complete board |
| Part | `--part U3` | The part and the space around it, with a yellow frame |
| Net | `--net /Power/VDD` | All objects of the net. Other objects are dim |
| Area | `--area 100,80,20,15` | This area, in millimetres. The first two numbers are its left and top position. Each number must be less than 2147 |
| Finding | `--object <UUID>`, up to 16 times, and `--note` | The objects of the finding, with frames. Other objects are dim. The note is on the picture and in the text |

A finding from KiCad or Copperline names its objects by UUID. Use its message as the note.

## Read the picture

- The rulers on the left and at the bottom are in millimetres. y goes down, as in KiCad.
- The first lines of the text give the exact board position of each pixel.
- The bottom side is seen through the board from the top. Nothing is mirrored, so a position is the same on both sides.
- A white name is a part or a pin. A green name is a net. A line connects a name to its object when the object could be another one, for example when a name is on another part.
- When a name has no space, it is not on the picture. The text gives the number of missing names. Select a smaller area to see them. The line of a net name can end on a pad, and then the picture does not show the number of this pad.
- A part without a pin on the shown layers has no name on the picture, for example a part on the bottom side when you select `--layers F.Cu`.
- A net with one object has no connection, so its name is only in the text, which gives the number of these nets.
- A yellow frame shows a selected object. A selected line on a layer that is not copper is also yellow.
- The legend at the bottom gives the colour of each copper layer. `+3` at its end means that there are three more layers. The text names all layers.

The letters always have the same size in pixels, also on a full board, and two names never cover each other. That is why a picture of a full board does not show each pin.

## Text

The text describes the area of the picture. All positions and sizes are exact and in millimetres.

- The position of a pixel, the side, the copper layers and the subject.
- The numbers of objects, and the numbers of names that have no space on the picture.
- The board outline. For a complete board, all its corners. For another crop, only the pieces that are near the area, and the box around the complete outline. This box can be 1 nm larger beside an arc, and it has the control points of a curve.
- Each part with its box, its pins and their nets. For the subject, also the form, size and corners of each pad. A part without a pin on the picture is only in a list with its side.
- Each net with its number of objects on the picture, and its pins in other places.
- Each track, via, zone, copper shape and text. For a selected area, each filled zone also has one line for each shown layer with a fill, with the part of the area that its copper covers. A teardrop has no such line, because its copper has the form of its outline. A pad or via names the layers where KiCad removed its copper. An outline with more than 200 corners has its box and the number of corners.

The subject comes before the other objects. For a finding, each selected object has its own line.

One reply contains one page. `next_line` is the number for `--line` to get the next page, or `null` on the last page. `total_lines` is the number of lines on all pages.

The text names what the picture does not show, for example a zone that KiCad has not filled, a part outside the board outline, or a layer that the board does not define.

Names and notes from a board can contain any bytes. Bytes that are not valid text, control characters and marks that change the direction of a text become `?`, so a name cannot look like another line.

### What is beneath a part

1. Get the part with `--part`. Its line gives its `box`.
2. Get this area on the layer of the other side, for example `--area 100,80,10,10 --layers F.Cu`. A box has the form `(left, top) to (right, bottom)`, and `--area` needs the left and top position, the width and the height.
3. The reply has each part, pin, net, track and via there. The lines `Copper of zone` say how much of the area the copper of a zone covers. `100 %` is a full area. For other values, a table gives the percentage in 4 x 4 cells: from left to right, with `/` before the next row. `0` is a cell without copper and `100` is a full cell.

The percentages are for the `Board area` in the first line of the text. It can be larger than the area that you selected: each side has at least 0.5 mm, and the longer side is at most 2.5 times as long as the shorter one. For a long and narrow part, select more than one area.

The box is parallel to the edges of the picture. For a part at an angle such as 45 degrees, the corners of the box are outside the part. Compare the positions with the pins of the part.

## Removed copper

KiCad can remove the unused copper of a pad or via from inner layers. Copperline uses the same rule as KiCad 10.0.9. The copper stays on a layer only if one of these conditions is true:

- A filled zone is connected to the pad or via on this layer.
- A track or arc of the same net on this layer overlaps the hole. An overlap with the removed ring is not sufficient.
- Another pad or via of the same net that is also on this layer overlaps it on any copper layer. Where one of them can lose its copper, only its hole counts. This is also so on a layer where a zone keeps its copper.

On a layer with a back drill, the hole is the larger hole of this drill. A `tertiary_drill` alone does not count. A pad without a plated hole connects others only on its first copper layer, and not at all if its hole removes all of its copper.

Two pads of one part never connect, and two pads that can both lose copper never connect. Graphic shapes do not count. Round edges that meet at one point do not overlap.

The rule was compared with the Gerber files of KiCad 10.0.9. All 39,407 pad and via layers of this type on the demonstration boards agree. On boards with random positions about 1 of 4,000 differs. Almost all of these agree when the other nets are not on the board. The known differences below explain the others. A layer without copper shows the hole as a thin outline.

There are seven known differences:

- Objects without a net connect to each other. If objects of different nets touch, KiCad gives some of them another net while it opens the board. Then its Gerber files can have more copper. Copperline uses only the nets in the file.
- For a pad with a special shape, Copperline uses the box around the shape. A pad or via near a corner of this box can keep copper that KiCad removes.
- For a pad with round and cut corners, Copperline uses straight lines for the round ones. It can miss an overlap of a few micrometres at such a corner.
- If only the round end of an arc overlaps a hole, KiCad does not always count it. For most of these arcs it does when the same arc is drawn in the other direction. Copperline always counts it.
- If a pad or via has drills from both sides and the `tertiary_drill` is the larger one, Copperline uses the normal hole. KiCad uses the size of the `backdrill` on all drilled layers, so it can keep more copper.
- KiCad uses the diameter of a counterbore or countersink as the hole. Copperline uses the normal hole, so KiCad can keep more copper.
- If a back drill is larger than the copper of its pad or via, Copperline can keep copper that KiCad removes. The same is possible beside a slot at an angle, and beside an oval pad that its round hole removes.

## The same picture each time

The same board and request give the same bytes each time. The tests compare them on each supported operating system. The drawing uses whole numbers. Arcs, curves and turned objects need floating-point numbers. These steps have one multiplication or division in each statement, so that a compiler cannot join two of them. The position of a pad on a part with an angle that is not a multiple of 90 degrees comes from the sine and cosine of the C library. Libraries can differ in the last digit, so there a position could differ by 1 nanometre. That is much less than a pixel, but it can change the edge of a shape by one level of colour. The letters are part of Copperline, so the picture does not depend on an installed font.

`installed_view` compares the hash of its pictures with recorded values. If a change in the drawing is intentional, look at the new pictures and then record the new hashes.

## Limits

- The picture shows no letters of board texts, dimensions, tables or images. The text gives the texts with their positions, and the number of other objects on a copper layer.
- A thin track is at least one pixel wide on the picture. Use the text for a width or a distance.
- Fill the zones in KiCad first. Without that, only the outline of a zone is visible.
- A picture is not a check. A rule check decides if a board is correct.
- A PNG file is at most 3 MiB.
- A picture and its text have a limit for their work. The KiCad 10 demonstration boards need less than 2% of it. After that limit the command gives `limit_exceeded`: select a smaller area or fewer layers.
- A back drill removes the copper on its layers. The picture shows its larger hole only from the side of the drill. The text gives its size and layers. If a pad or via has back drills of two sizes, only the larger size is known. A counterbore or countersink is only in the text.
- KiCad draws the hole of an unplated pad as filled copper in some exports. Copperline shows the hole.
