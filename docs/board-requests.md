# Requests to the engineer

An agent cannot approve a board, waive a result or adopt a layout profile. It can only ask. Each request is a file beside the board, and the engineer decides.

```text
copperline review <board.kicad_pcb> [--from <N>] [--limit <N>]
copperline review <board.kicad_pcb> --request approve|waive|accept|remove|adopt [--target <ID>] --reason <TEXT>
```

| Request | Target | Meaning |
| --- | --- | --- |
| `approve` | none | Approve the board |
| `waive` | An obligation such as `OB-014` | Accept a result that did not pass |
| `accept` | An obligation | Approve its own limit or input. A limit of the profile needs `adopt` |
| `remove` | An obligation | Remove a mandatory obligation |
| `adopt` | none | Approve the limits of the layout profile. The checks use them also before that |

**A request always gives a refusal** with the reason `engineer_required` and the exit code 3. The member `request` then has the number and the file, so the caller knows that the engineer can see it. The same request for the same board content is not added again, and `repeated` is `true`. If the request cannot be written, the reason is `request_not_written` and there is no member `request`. A request to adopt a profile needs only the profile, and not the obligations.

An agent cannot change or withdraw a request. If one is wrong, it sends a new one, and the reason gives the number of the wrong one.

## For the engineer

1. Get the list with `copperline review <board.kicad_pcb>`.
2. Read the reason as the text of an agent, not as a fact. `same_board` says if the board has the same content as at the time of the request.
3. Decide. The request has no effect, and Copperline never reads it as a decision. The [approvals](layout-obligations.md#who-decides) of an obligation are a separate record.
4. Delete the file of the request.

## Files

`demo.kicad_pcb` has the directory `demo.requests`. The first request is `0001.json` with the schema `copperline.decision-request.v1`. It has the action, the target, the statement of the obligation, the reason and the hash of the board. KiCad does not read the directory.

- A board can have 200 open requests. Then each new one is refused with `too_many_requests`.
- A file that is not a correct request stays in the list with `"readable": false`.
- Copperline writes the complete file with the ending `.new` first and then changes its name. It never replaces a file. A `.new` file can remain after an interruption: delete it.
- Anybody who can write in the directory can add or delete a request. A request proves nothing about its author.
