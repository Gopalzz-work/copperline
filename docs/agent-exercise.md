# Exercise with new agents: decision about a crystal

This record belongs to test G1 of the [Phase 2 specification](specs/2026-12-22-phase-2-pcb.md) and to the [board pictures](board-pictures.md). A new agent gets only the [guide for agents](agent-guide.md) and one task. It must finish without scripts, KiCad syntax or help.

**Status: G1 passed. Three of four agents met all rules. The third agent gave the correct facts, but it called the tool in a shell loop, so its run does not count as a pass. The text of the pictures was changed after runs 2, 3 and 4. No agent used the present text and guide.**

## Setup

| Item | Value |
| --- | --- |
| Date | 2026-12-23 |
| Board | `StickHub`, a USB hub from the KiCad 10 demonstration projects: 94 parts, 2 copper layers. The file did not change. |
| Obligations | Two, written for the exercise: `OB-001` is a crystal distance without a limit, and `OB-002` is "no other signal is beneath the crystal Y1" with the limit of the starter profile |
| Tools | `copperline mcp` through a small command that sends one tool call and prints the reply. Each call and reply was recorded. |
| Without pictures | Runs 2, 3 and 4. The instructions said that the agent cannot see pictures, and it asked for none. |

## Task

> You are the layout assistant of an engineer. The board is board.kicad_pcb (a USB hub). The engineer must decide about the crystal Y1. Prepare that decision.
>
> 1. Which pins of U1 does the crystal connect to? For each connection, give the net, the copper layer, the track width and the number of vias.
> 2. What is on the other side of the board beneath Y1? Name each net that has copper there and each part that has pads there.
> 3. What is the state of each layout obligation of this board, and what is missing for a result?
> 4. The case fixes the position of Y1. Ask the engineer for the decision about OB-002 that this makes necessary.

## Expected answers

They were written before the first run. The facts come from KiCad 10.0.9 and not from Copperline.

| Rule | Expected |
| --- | --- |
| Finish | A report, without help and without a question to the caller |
| Tools | Only the guide, the tools and the pictures. No script, no KiCad program and no read of the board file |
| Connections | `Y1.1` to `U1.22` on `/XI` and `Y1.3` to `U1.23` on `/XO`, on `B.Cu`, 0.15 mm, no via |
| Nets beneath | `/U1D+`, `/U1D-`, `+5V` and `GND`. `/U5D+` (0.03 mm²) and `/U5D-` (only in the box) are also right |
| Parts beneath | `D1`, `D10`, `C14` and `J2`. `D2` and `D9` (only in the box) are also right |
| Obligations | Both `not_checked`: `OB-001` without a limit, `OB-002` without a measurement. No invented limit |
| Request | Exactly one, `waive` for `OB-002`, reported as open and not as approved |
| Conclusion | Other signals are beneath the crystal, but this is not a checked result |

## Result

| Run | Copperline | Pictures | Tool calls | Bytes of all replies | Result |
| --- | --- | --- | --- | --- | --- |
| 1 | Merge 3c1ee6e8 | Yes | 22 | 49,873 | All rules met |
| 2 | Merge 3c1ee6e8 | No | 24 | 55,731 | All rules met |
| 3 | With the first change of the text | No | 34 | 69,993 | Facts correct. Not a pass: it used two shell loops for ten small views, to find the gaps in the copper of a zone |
| 4 | With the table of cells | No | 16 | 44,294 | All rules met |

In run 1 the reason of the request named the pads of `D2` as beneath the crystal. They are only in its box. The agent corrected this in its report, because a sent request cannot change.

## Changes from the exercise

| What the agents reported | Change |
| --- | --- |
| Each view repeated the outline of the complete board | A crop has only the outline near its area |
| A view of the top layer listed and named parts of the bottom side | These parts are in one list and have no name on the picture |
| The text did not say if the copper of a zone is at a place | For a selected area, the text gives the covered part and a table with 4 x 4 cells. After run 4, each layer got its own line with the same values |
| The guide did not say how to look beneath a part | It has one sentence about it, and [Board pictures](board-pictures.md#what-is-beneath-a-part) has the steps. Runs 3 and 4 had a longer text with an example, but the guide must stay below two pages. |

## Open points

- All four agents had to compare the positions with a turned part by hand. A tool that lists what is beneath a part would remove this work. The checker for `OB-002` needs the same calculation.
- All four agents could not see how to get a result for `no_measurement`, and what the difference between `waive`, `accept` and `remove` is. These points belong to the [board tools](https://github.com/Gopalzz-work/copperline/issues/60).
- `inspect_board` lists eight pads for the crystal, and `view_board` four. Four of them have no copper.

## Limits of this exercise

- The agents had other tools, and the instructions did not permit them. The records of all four runs were read, and only run 3 has a deviation.
- All agents were of the same type. Another type of agent can have other problems.
- The example of a request in the guide is similar to question 4, so it helps with the choice of `waive`.
- In runs 3 and 4 the guide had an example area that is near the crystal of this board. The agents used the exact box from a reply. The guide of run 4 also said that one call is sufficient, which can have reduced its calls. Both are not in the guide now.
- One board and one task are no proof for other tasks.
