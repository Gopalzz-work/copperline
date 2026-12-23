# Fast lookups and previews

Three operations answer from the project files in memory: the pins of one net, the result of a new value, and the result of a new place for one block. A server process that keeps its session answers without a start of KiCad. The same operations are commands and tools of the [MCP server](mcp-server.md).

**A preview is not a verification.** It writes no file. The report lists each external check, such as the electrical rules check of KiCad, with the status `not_checked`. `complete` is always `false` for a preview.

```sh
copperline lookup <project> --net <NAME> [--revision <sha256>]
copperline preview <project> --sheet <file> --reference <REF> --value <VALUE> [--revision <sha256>]
copperline preview <project> --sheet <file> --reference <REF> --place [--revision <sha256>]
```

| Operation | Tool | Result |
| --- | --- | --- |
| Lookup | `lookup_net` | Each net with this name: its other names and its pins. The name is that of a label or a power symbol, or a full name such as `/CH_A/OUT`. A local name in a sheet with two instances gives two nets. |
| Value | `preview_value` | The changed part in each instance of the sheet, the old and the new value, and the SHA-256 of the edited sheet. |
| Place | `preview_block` | The old and the new place of each symbol of the block, and the SHA-256 of the edited sheet. A block is the [group](relayout-cli.md#what-moves) of the named part. It can have 25 parts. All other elements stay. |

| Exit | Meaning |
| ---: | --- |
| 0 | The report has the result. A lookup without a net has `found: false`. |
| 1 | Internal error or output error |
| 2 | Invalid input, or an edit that is not possible |
| 4 | The project has another revision, or a file changed during the operation. The report has no result. |
| 5, 6, 7 | KiCad failed, did not answer in time, or is not a supported installation |

`revision` in each report is a digest of the project file, the recorded toolchain and all sheets. Give it to the next request with `--revision` to refuse other files. `result_revision` is the revision of the project after the edit.

`next` has the command that makes the edit. For a value, this is a [preview with KiCad](edits.md) that a person can confirm. For a place, it is a [copy with the new layout](relayout-cli.md).

## Native checks

Each preview reads the edited sheet again with the same reader and compares it with the project before the edit.

| Check | Value | Place |
| --- | --- | --- |
| `connections` | Each pin has the same net. | Each pin has the same net. |
| `symbols` | Only the value of the named part differs. | All symbols and fields are equal. |
| `names`, `identifiers` | Equal | Equal |
| `places` | Equal | Only elements of the block moved. |
| `readability` | Not checked. The new text can be longer. | No element covers another one, and no crossing is near a connection. |

`invalidated` names the results that a person must get again after the edit, for example a simulation or an approval.

The value of a power symbol is the name of a net, so a new value for it is refused (`power_symbol`). A part with more than one unit in the sheet is refused for a new value (`invalid_target`), and for a new place if its units are in more than one group (`divided_part`). A generated sheet with the layout style `overview` has fixed zones, so a new place is refused (`generated_overview`).

The project must be in the subset of [schematic generation](schematic-generation.md): all sheets in one directory, symbols without rotation and no buses. The reader refuses each other element that can change a connection.

## Session

A command starts with an empty session, so it always computes everything. The MCP server keeps one session for these three tools.

| Data | Rule |
| --- | --- |
| Sheets, project file and recorded toolchain | Each request reads all files again and compares each byte. A time stamp has no effect. Only a changed sheet is parsed again. The connections between the sheets are always joined again. |
| KiCad installation | One entry for each installation: its paths and each byte of its `kicad-cli`, library tables and sample libraries. If one byte or a setting differs, Copperline asks KiCad for its version again. |
| After the result | All project files are compared one more time. If one differs, the result is discarded with the reason `stale_result`. |
| `"full": true` | Forget the session first and compute everything. The report must be equal. |

The result of a tool has the member `session`. It says what the request did, and it is not in the report, because equal files give equal reports.

| Member | Meaning |
| --- | --- |
| `files_compared` | Files read and compared. A file can count more than once. |
| `files_parsed`, `files_reused` | Sheets parsed, and sheets taken from the session, also for the edited project |
| `installations_checked`, `installations_reused` | KiCad installations with version calls, and with a known identity |
| `kicad_processes` | Started KiCad processes. It is 0 for a warm request, except for an installation that the session cannot keep. |

**Limits:**

- The shared libraries that `kicad-cli` loads are not compared. So a session is used only by operations that do not run KiCad. Each check, apply and upgrade asks the installation again.
- An installation is never kept if its `kicad-cli` is a script or is larger than 32 MiB, if its version call failed or stopped, or if a library table or a sample library is missing. Each request then starts it again. Set `KICAD_CLI` to a good installation: these operations then do not start the other ones.
- The session has space for 32 MiB of KiCad files. If several installations need more together and `KICAD_CLI` is not set, a request can start some of them again.
- The comparison does not include file permissions and shared libraries. If a changed one stops `kicad-cli`, a warm request still answers with the earlier version, and only a full run or a KiCad check finds the problem.
- A person can change a file after the last comparison. Use `revision` in the next request to find this.

## Speed

See [benchmark](benchmark.md).
