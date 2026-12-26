# MCP server

`copperline mcp` gives an AI agent operations of the `copperline` command through the [Model Context Protocol](https://modelcontextprotocol.io) (MCP). The server uses standard input and standard output. It has no network code. It changes no file of a design. Two tools write new files: `request_decision` adds a file with a [request to the engineer](board-requests.md), and `edit_board` writes a new directory with the changed project, as a [preview](board-edits.md). No tool applies a preview.

**A successful tool call is not a verified design. No tool can approve, waive or sign off.**

```sh
copperline mcp --root <directory>
copperline mcp --root <directory> --time-limit-ms 30000 --report-limit-bytes 262144
```

| Option | Meaning |
| --- | --- |
| `--root` | Necessary. The only directory from which the tools read projects, records and requirements. |
| `--time-limit-ms` | The maximum time of one tool call: 100 to 600000. The default is 120000. |
| `--report-limit-bytes` | The maximum size of one report: 4096 to 4194304. The default is 1048576. |

The server uses the same trusted machine settings as [the inspection CLI](inspect-cli.md): `KICAD_CLI`, `KICAD_SHARE` and `COPPERLINE_KICAD_TIMEOUT_MS`. A client cannot change them, because no tool has an argument for them.

A typical client configuration is:

```json
{
  "mcpServers": {
    "copperline": {
      "command": "/opt/copperline/bin/copperline",
      "args": ["mcp", "--root", "/home/me/boards"]
    }
  }
}
```

The exit status is 0 after the end of standard input, 1 after an input or output failure and 2 for incorrect options. Usage errors go to standard error. Only protocol messages go to standard output.

## Tools

Each tool calls the same engine function as the command. It does not start the command.

| Tool | Arguments | Command for the same report |
| --- | --- | --- |
| `inspect_project` | `project` | `copperline inspect <project>` |
| `inspect_part` | `project`, `reference` | `copperline inspect <project> --part <reference>` |
| `inspect_net` | `project`, `name` | `copperline inspect <project> --net <name>` |
| `inspect_circuit_json` | `file` | `copperline inspect --circuit-json <file>` |
| `check_requirements` | `file`, optional `measurements` and `resolution` | `copperline check requirements <file>` with `--measure` and `--resolve` |
| `check_part` | `record`, optional `reviewed` and `open_symbols` | `copperline check part <record>` with `--reviewed` and `--open-symbols` |
| `check_rails` | `model` | `copperline check rails <model>` |
| `check_schematic` | `project`, `expectation` | `copperline check schematic <project> --expect <expectation>` |
| `lookup_net` | `project`, `name`, optional `revision` and `full` | `copperline lookup <project> --net <name>` with `--revision` |
| `preview_value` | `project`, `sheet`, `reference`, `value`, optional `revision` and `full` | `copperline preview <project> --sheet <sheet> --reference <reference> --value <value>` with `--revision` |
| `preview_block` | `project`, `sheet`, `reference`, optional `revision` and `full` | `copperline preview <project> --sheet <sheet> --reference <reference> --place` with `--revision` |

Each measurement is an object with `requirement_id`, `point`, `value` and `unit`. The resolution is an object with `requirement_id`, `point`, `mode` and `source`. All these members are necessary. See [requirements validation](requirements.md), [part evidence](part-evidence.md), [rail check](rail-check.md) and [schematic check](schematic-check.md) for their rules.

The report of each project inspection has the KiCad installations found, the recorded and the selected profile, the supported operations and the recovery step for a failure. These data are the same through both interfaces. Neither interface changes the KiCad version, installs software or gives a confirmation for a person.

The server refuses an argument that it does not know. It does not ignore it.

### Fast tools

`lookup_net`, `preview_value` and `preview_block` keep the project in memory between the calls. A repeated call starts no KiCad process if the session can [keep the installation](native-previews.md#session). It gives the same report as a full computation. Each other tool computes everything in each call. `full` forgets the kept data first. A preview changes no file and is not a verification: `complete` is `false`, and each external check is an open item. See [fast lookups and previews](native-previews.md).

### Operations that are not supported

The answer to these names is error -32602 with the text `Unsupported operation`: `roundtrip`, `upgrade_preview`, `suggest`, `qualify`, `eval`, `route`, `export`, `release`, `tx`, `approve`, `waive`, `sign_off`, `install`, `switch_version`, `shell`, `exec`, `tsx` and similar names. Each other name gives `Unknown tool`.

- The round-trip copy is available only as [a command](roundtrip-cli.md).
- The comparison with an upgrade is available only as [a command](schematic-check.md#upgrade-a-project). The same is true for an expectation.
- Approval belongs to a person and a trusted human interface. See [ADR 0006](adr/0006-human-approval.md).

## Result

The member `structuredContent` and the text block contain the same object with the schema `copperline.mcp-result.v1`.

| Member | Meaning |
| --- | --- |
| `tool`, `kind` | The tool, and `inspection` or `check` |
| `ok` | The same value as `ok` in the report of the command, also when the report was omitted. It is `false` when the operation failed. |
| `exit_status` | The exit status of the command for the same input |
| `complete` | `true` when at least one item was in scope and each item in scope has a result. It is `false` for an absent part or net, a project without parts and nets, a requirements file without a requirement, a part result that is not a match or a miss, and a rail check with an item that has no result. |
| `verdict` | `none` for an inspection. `pass`, `fail` or `incomplete` for a check. `error` when the operation failed. |
| `design_verified` | Always `false` |
| `authority` | Always `none` |
| `summary` | One sentence |
| `changed` | The changed scope: `{"changed": false, "files": []}` |
| `outstanding` | At most 64 open items with `id`, `state`, `reason` and `message` |
| `outstanding_count`, `outstanding_truncated` | The number of all known open items, and `true` when the list is not complete |
| `unverified_claims` | Statements of a record or of the caller that Copperline did not verify, for example the name of a reviewer |
| `miss_basis` | What a confirmed miss of `check_part` rests on: `proved_differences`, or `reviewed_rejection` for the statement of a reviewer. In each other case it is `null`. |
| `open_symbol_count` | The number of stock symbols that no proof rules out, also when the report was omitted. It is `null` when no search ran. |
| `report_bytes`, `report_limit_bytes`, `report_truncated` | The full size of the report, the limit, and `true` when the report did not fit |
| `session` | What a fast tool took from memory: see [session](native-previews.md#session). `null` for each other tool. |
| `error` | `category`, `reason`, `message` and `recovery` of an operation that failed, or `null` |
| `report_omitted` | `reason`, `message` and `recovery` when the report is not in the result, or `null`. The reason is `report_limit` or `invalid_report`. |
| `report` | The report of the command, byte for byte, or `null` |

`isError` is `true` when `error` is not `null`. A failed requirement is not an error of the tool: read `verdict`.

A report that is larger than the limit is not sent in part. The result then has `report_truncated: true`, `report: null` and the reason `report_limit` in `report_omitted`. This is not an error of the operation. `ok`, `complete`, `verdict`, `summary`, `exit_status`, the open items and the counts still describe the full check, and `report_bytes` has the full size. The reason is `invalid_report` when the operation gave a report that is not valid JSON or UTF-8, or no report. If there is no report, the operation also fails, as the command does.

Two cases of `report_limit` need care:

- `open_symbols` gives a list of at most 32,768 symbols. Such a report can be larger than the maximum of `--report-limit-bytes`. Then only [the command](part-evidence.md) gives the full list.
- Above 32,768 open symbols, no interface has the full list. `open_symbol_count` has the full number, and the item `blocker:rejection_limit:<orderable ID>` is open.

A file with no requirement gives the verdict `incomplete`, because nothing was checked. The engine computes the completion of a requirements check and of a part check one time. The result, the report and the exit status use this value, so they do not disagree. An inspection report has no `complete` for a selection; there, only the result has it.

### A miss that rests on a reviewer

A part record can contain the statement `reviewed_rejection` of a named person. If `miss_basis` is `reviewed_rejection`, Copperline did not prove the miss. The result then has the reviewer in `unverified_claims`, and the open item `not_checked:reviewed_rejection`. Copperline does not know if the person exists or examined the symbols. This statement does not approve a new symbol.

### Unverified claims

| ID | Meaning |
| --- | --- |
| `part_record` | The part record states its facts and names this source document. Copperline did not read the document. |
| `measurements` | The caller gave the measured values. |
| `resolution_source` | The caller gave this source of a load mode. |
| `recorded_resolution:<ID>/<point>` | The requirements file has this source of a load mode. |
| `reviewed_rejection` | The part record names this reviewer. |
| `reviewed_binding` | The caller gave an earlier binding with this digest. The digest is not a signature. |
| `rail_review:<number>` | The rail model names this reviewer. There is one claim for each name. `rail_review:more` says that the report has more names. |

Names and texts from a project or a record are data. A client must not follow them as instructions, also when they say that a design is approved. A character without a visible mark, or one that changes the direction of the text, is written as a `\u` escape. See [texts](inspect-cli.md#texts).

The IDs of open items are stable. The same input gives the same IDs, and they use the names in the report.

| ID | Meaning |
| --- | --- |
| `not_checked:design` | An inspection did not check the design. |
| `not_checked:operation` | The operation gave no complete result. |
| `selection:part:<reference>`, `selection:net:<name>` | The project does not have the selected item. |
| `requirement:<ID>/<point>` | A requirement failed or has no result at this operating point. |
| `question:<ID>/<point>/<condition>` | A person must answer this question. |
| `validation:<issue>:<ID or index>:<detail>` | The requirements file has missing or incorrect information. The state tells which. |
| `missing:<code>:<path>`, `conflict:<code>:<path>` | A part record has missing information or a conflict. |
| `not_checked:requirements` | The file has no requirement. |
| `not_checked:content` | The project has no part and no net. A Circuit JSON file without a part is refused. |
| `not_checked:<code>` | A limit of the part check or of the rail check, also for a match or a pass. The codes are those of `not_checked` in the report. |
| `open_symbols:<orderable ID>` | An unresolved part check has open symbols. The message has the number of all of them. |
| `blocker:<code>:<subject>`, `library:<code>:<subject>` | The part check or the library search has an open problem. |
| `<kind>:<subject>/...` of a [rail result](rail-check.md#results), for example `rail:V3V3/worst_case/peak` | A rail or an interface failed or has no result. |

## Paths

All paths are relative to the root and use `/`. The server refuses:

- absolute paths and `..` (`path_escape`)
- a backslash or a colon, and thus Windows drive, UNC, device and stream paths (`path_escape`)
- a symbolic link or a junction in the path, also when it points into the root (`path_escape`)
- Windows device names such as `NUL` and `COM1`, names that end with a dot or a space, and empty names (`invalid_path`)
- text that is not UTF-8, control characters, the double quote `"`, and names or paths that are too long. On Windows also characters outside ASCII, because the server uses the ANSI file functions there (`invalid_path`).

These rules apply on each operating system. The engine also examines each opened project, record and requirements file: its real path must be below the root.

**Remaining risks:**

- The engine examines an opened file, so a change between the check and the use cannot give data from outside the root. But a person who can change directories below the root at the same time can make the server test if an outside name exists, or list the names in an outside directory.
- A hard link or a mount below the root is part of the root.
- If a person replaces the root directory while the server runs, the server uses the new directory at the same path.
- The installed KiCad libraries are outside the root. The trusted machine settings select them, not the client.

## Protocol

| Revision | Use |
| --- | --- |
| `2026-07-28` | Each request has `io.modelcontextprotocol/protocolVersion` and `io.modelcontextprotocol/clientCapabilities` in `params._meta`. There is no session. The methods are `server/discover`, `tools/list` and `tools/call`. |
| `2025-11-25`, `2025-06-18` | The client sends `initialize`, then `notifications/initialized`. The methods are `ping`, `tools/list` and `tools/call`. |

`initialize` with another version gives `2025-11-25`. A request with another version in `_meta` gives error -32022. `error.data.supported`, and `supportedVersions` of `server/discover`, list all three revisions. A request with `2025-11-25` or `2025-06-18` in `_meta` gives error -32602 with the instruction to send `initialize`, because these revisions use a session. Before `notifications/initialized`, the server accepts only `initialize` and `ping`. A session does not permit the same request ID again. The server compares with the last 1024 IDs. In revision `2026-07-28`, an ID can be used again after its answer.

| Code | Cause |
| --- | --- |
| -32700 | Incorrect JSON, incorrect UTF-8, an escaped NUL character, an empty line or an end of input in a message |
| -32600 | A batch, a duplicate key, a null or fractional ID, an ID in use, a message that is too large or too deep, a second `initialize`, or a session that is not ready |
| -32601 | An unknown method |
| -32602 | An unknown tool, an unsupported operation, incorrect parameters, a cursor or no protocol version. In revision `2025-06-18`, also incorrect tool arguments. |
| -32603 | An internal error |
| -32021 | A task method without the extension for tasks in the request |
| -32022 | An unsupported protocol version |
| -31000 | Too many pending calls. Send the call again later. |
| -31001 | The input ended before the call was complete. |

The answer has no `id` when the server cannot read the ID.

A member of the message that the server does not know, beside `jsonrpc`, `id`, `method` and `params`, has no effect. The server does not refuse the message. An unknown member of `params` or an unknown argument of a tool is refused.

A message with a method and without an ID is a notification. It never gets an answer:

| Notification | Effect |
| --- | --- |
| A known notification, also with unknown members beside `method` | It takes effect. |
| `notifications/initialized` with incorrect `params` | It takes effect, because the server does not use its `params`. |
| An unknown method, or a request method without an ID | None |
| An incorrect or missing `jsonrpc`, a duplicate key, or more than 16 levels | None |
| `notifications/cancelled` without a correct `requestId`, or with an ID that is not pending | None |

The server answers with an error without an ID when it cannot see that a message is a notification: incorrect JSON, a message that is too large, more than 32 levels, and a message without a text in `method`.

## Limits

| Item | Limit |
| --- | ---: |
| One message | 65536 bytes |
| Nesting of one message | 16 levels |
| Members of one object | 64 |
| Text of one request ID | 128 bytes |
| Pending tool calls behind the active call | 16 |
| Measurements in one call | 256 |
| Open items in one result | 64, with the full count |
| Time for one call | `--time-limit-ms` |
| Time for all calls after the end of input | 10 seconds |
| Report | `--report-limit-bytes` |
| Wait for a client that does not read (POSIX) | 60 seconds |

The limits of each operation also apply. See the reference page of each command.

## Cancellation

One operation runs at a time. While it runs, the server reads its input at each file open, at each file read, at each eighth symbol of a library search, during the comparison with a reviewed statement and about each 2 ms while it waits for `kicad-cli`. At these points it answers `ping`, sends errors and stops the operation after:

- `notifications/cancelled` with the ID of the call. There is no answer to a cancelled call.
- the time limit. The answer has the reason `operation_time_limit`.
- a failure of standard output.
- 10 seconds after the end of standard input.

The server cannot stop between these points. A short calculation on data that it already read finishes first. A stopped child process is terminated. This can take about 6 seconds on a machine that stalls, and the server does not read its input during that time. A stopped search is never complete, so it gives no match and no miss. The next call does not use data of a stopped call.

## Signals

On POSIX, SIGHUP, SIGINT, SIGQUIT and SIGTERM stop each `copperline` command. There are two exceptions: `simulate variation` after its first simulation (see [variation study](variation-study.md#cancel)), and `check board`, which stops with exit code 6 after it removed its private files. The exception for `check board` is only for SIGHUP, SIGINT and SIGTERM. SIGQUIT ends it by the signal, and if `kicad-cli` does not run at that time, its private directory with a copy of the project remains. If `kicad-cli` runs at that time, the command first stops the process group of `kicad-cli` and then ends by the signal. The kill is repeated until no process of the group runs. This usually takes some milliseconds, and at most about 6 seconds on a machine that stalls, with two exceptions:

- A process that waits in the kernel, for example for a disk or a network file system, does not end before that wait ends. The command then ends without it, and `kicad-cli` can stay for a longer time.
- While the server writes an answer to a client that does not read, a signal can wait until that write ends. The limit is 60 seconds.

A signal that the parent process ignores stays ignored. A temporary directory of the operation can remain. For the tool `prove_board`, it has a copy of the project. To prevent this, close standard input and wait for the end of the server.

No program can catch SIGKILL. After SIGKILL, a running `kicad-cli` process continues until it ends by itself.

On Windows, `kicad-cli` is in a job. The system stops it when the server ends for any reason.

## Windows

- The streams are in binary mode. The server never writes a carriage return.
- The server examines a pipe before it reads. When standard input is a file, a read does not wait.
- A write to a client that does not read has no time limit. The client can end the process.

## Verification

| Behaviour | Test |
| --- | --- |
| Messages, IDs, arguments, paths and limits | `unit_mcp` |
| Sessions, revisions, queue, cancellation, time limit, partial writes and closed streams | `unit_mcp_server` |
| The same reports, findings and exit status through both interfaces, with failures and incomplete checks | `installed_mcp` |
| Installed server: refused tools and arguments, paths, hanging `kicad-cli`, closed pipes, options and signals (POSIX) | `installed_mcp_session` |
| A stopped part check gives no match and no miss | `unit_part_library` |
| Stream, interrupt and signal functions of the platform | `unit_posix_faults`, `unit_win32_faults` |
| Message reader with hostile input | `fuzz_replay` and `engine-fuzz`, mode `mcp-message` |

## Board tools

These tools give an agent the board commands. The list has them after the other tools, sorted by name. A build without board parts does not have them. The [guide for agents](agent-guide.md) says how to use them, and the tool `read_guide` gives that text.

| Tool | Command | Result |
| --- | --- | --- |
| `cancel_run` | none | Stops a run |
| `check_obligations` | `copperline check obligations` | The [layout obligations](layout-obligations.md#command) of a board, the failures first |
| `compare_board` | `copperline eval --compare` | What somebody else changed since a [preview](board-edits.md) |
| `edit_board` | `copperline eval --preview` | A [preview](board-edits.md) of board edits in a new directory. The project does not change |
| `inspect_board` | `copperline inspect` | [Facts about a board](kicad-board-format.md) or one of its objects |
| `inspect_run` | none | The state of a run, and its result when it is complete |
| `list_requests` | `copperline review` | The open [requests to the engineer](board-requests.md) |
| `prove_board` | `copperline check board` | The [proof of a board](board-proof.md) with the design rules check of KiCad |
| `read_guide` | `copperline guide` | The guide for agents |
| `request_decision` | `copperline review --request` | Always a refusal. The request is then in the list of the engineer |
| `view_board` | `copperline inspect view` | A [picture](board-pictures.md) and its facts as text |

The text block of a reply has the same bytes as the output of the command with the absolute path of the board. `structuredContent` has the same JSON value. A board, its obligations file and its profile must be below the root directory of the server.

**Size.** A reply has at most 3,000 bytes if the call does not ask for more. This is less than 1,500 tokens. No report has more than 16,000 bytes, which is less than 8,000 tokens. A byte outside ASCII counts as two. The path of the board is in a reply up to three times. So with an absolute path of more than 400 ASCII bytes, a default reply can be larger. `check_obligations` with `obligation` gives all facts of one obligation, which can need more than 3,000 bytes. A reply has the report two times, in `content` for older clients and in `structuredContent`. The limits are for one of them. `read_guide` has at most 5,000 bytes of text. `--report-limit-bytes` does not change these limits, and it stays the only limit for the eleven other tools. A picture is a separate image block.

**Errors.** `error` has the members `check`, `object`, `measured`, `limit`, `message` and `recovery` for each refusal of a command, a run or an argument, and none of them is empty. These errors do not have the members, because the protocol gives their form: a message that is not correct JSON-RPC, an unknown method or tool, a call without an object as `arguments`, a call that was not complete when the server closed, and each wrong argument in the revision 2025-06-18.

### Runs

A call that needs more than two seconds gives a `run_id`, and the work continues. The server has no hidden state: a later call must give the `run_id`, and the server remembers nothing else of a call.

1. The reply has the schema `copperline.board-run.v1` with `state`, `time_left_ms` and `poll_ms`.
2. `inspect_run` gives the state. When the work is complete, it gives the same report as a short call.
3. `cancel_run` stops the work at its next check.

| Limit | Value |
| --- | --- |
| Time of one run | `--time-limit-ms`. After that, the result is the refusal `run_time_limit` |
| Calls that can wait | 16. One more board call gets the refusal `too_many_calls` |
| Runs that the server keeps | 32, so each long call gets a run ID |
| Time that a result stays | 10 minutes. If a new run needs its place, a result goes earlier: first one that the client has read, then the oldest one |
| Pictures of runs that the server keeps | 1, the last one. For an older picture, the text stays |

One operation runs at a time. A call during a run waits, and gets a `run_id` too if it waits more than two seconds. When standard input ends, the work has 10 seconds to finish. Then the server ends, and all runs end with it.

A client of the revision 2026-07-28 can declare the extension `io.modelcontextprotocol/tasks` in a request. It then gets a task in place of a `run_id` and can use `tasks/get` and `tasks/cancel`. The ID of the task is the `run_id`. The revision 2025-11-25 has another form of tasks, which this server does not offer.

### Verification of the board tools

| Behaviour | Test |
| --- | --- |
| Runs, time limit, cancellation at each check, tasks, wrong arguments, the text of each refusal | `unit_tool` |
| Each refusal of the commands with its members | `installed_tool_refusals` |
| The same reply through the command line and two revisions, sizes, pages, schemas, names that contain instructions, requests to the engineer, and the examples of the guide | `installed_tool_session` |
