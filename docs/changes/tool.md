# Board tools for agents

## Added

- Added eight tools for boards to the MCP server: `inspect_board`, `view_board`, `check_obligations`, `list_requests`, `request_decision`, `read_guide`, `inspect_run` and `cancel_run`. A call gives the same report as the command, in each protocol revision. [Issue #60](https://github.com/Gopalzz-work/copperline/issues/60).
- Added runs. Work that needs more than two seconds gets a run ID. It has a time limit and can be cancelled. A client with the tasks extension of the revision 2026-07-28 can use tasks.
- Added `copperline check obligations`. It reports the layout obligations of a board, the failures first and in pages. No checker is connected yet, so an obligation has no measured result.
- Added `copperline review <board>`. An agent can ask for an approval, a waiver or the adoption of a profile. The answer is always a refusal, and the request goes into the list of the engineer.
- Added `copperline guide` and a guide of two pages for agents.
- Added `--picture` to `copperline inspect view`.

## Changed

- `check obligations` says in `unmeasured` how many obligations this version cannot measure, and what an agent can do. A test with two new agents showed that they could not know this.
- `copperline inspect --part` marks a pad without copper with `"copper": false`.
- The descriptions of `check_obligations` and `request_decision` explain `mandatory`, `advisory`, `match`, `object_unknown` and each action.
- Each error of a board command names the check, the object, the measured value, the limit and the next step.
- A page of text about a picture has at most 2,400 bytes. It had 4,096.
- The lists `unknown_items` and `skipped_items` of a board report stop at the size of a normal reply. `truncated` is then `true`, and `total` still counts all items.
- A board part registers its tools for agents with a `TOOL` record.

## Corrected

- On Windows, commands that run at the same time do not fail with `request_not_written` or `invalid_destination` when another program reads their directory for a short time. All opens of a command or of an MCP call together wait for at most about one second.

## Documents

| Question | Read |
| --- | --- |
| How does an agent use the tools? | [Guide for agents](../agent-guide.md) |
| Which tools, limits and runs does the server have? | [Board tools](../mcp-server.md#board-tools) |
| How do I get the results of the layout obligations? | [Command](../layout-obligations.md#command) |
| How does an engineer see the requests of an agent? | [Requests to the engineer](../board-requests.md) |
| How does a ticket add a tool? | [Tools for agents](../agents/board-parts.md#tools-for-agents) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/tool.md) |

## Manual C review

Reviewed files: `board_args.c`, `board_request.c`, `guide_cli.c`, `obligation_check.c`, `obligation_cli.c`, `refusal.c`, `request_cli.c`, `tool_answer.c`, `tool_call.c`, `tool_run.c`, `tool_server.c`, `tool_table.c`, their headers, `mcp_extension.h`, and the changes in the files of the server, the board and the pictures.

| Subject | Finding |
| --- | --- |
| Memory | No allocation. The state of the runs with one picture is static. The obligations with their texts need about 115 MB and use the shared command storage, so they need no more space in the program. |
| Stack | Measured with GCC 13 and `-fcallgraph-info=su`. The largest frame of the new files is 4,864 bytes. The deepest path of a board tool, with the call through the pointer added by hand, is about 21,000 bytes. The limit is 32,768 bytes. |
| Function pointers | `CpTool` has the function of a command, and `CpMcpExtension` connects the server to the board tools. These are exceptions to rule 9 of the Power of Ten. All targets are constants that the build generates from `engine/parts`. |
| Integer safety | Numbers from a caller have at most nine digits, and each option has a range. Times are 64-bit milliseconds, and a subtraction comes after a comparison. |
| Loops | Each loop has a bound from an array or a constant. The board reader and the drawing now ask for a stop at fixed amounts of work. |
| Input | The server checks each argument against the description of the tool. It checks that a file is below its root before the command opens it. A command compares each obligation file and request with its schema. |
| Output | Only `request_decision` writes. It writes a new file with another name and then moves it. The move refuses an existing file. The server reports a failure as `request_not_written`. |
| Text from a design | Names and statements are only JSON strings. No text selects a tool, an option or a file. |
| Suppressions | `bugprone-easily-swappable-parameters` for functions with two similar parameters, in the same form as the other files. `cppcoreguidelines-avoid-non-const-global-variables` for the static state. `concurrency-mt-unsafe` for one call of `gmtime` in a program with one thread. |
| Evidence | `unit_tool` runs the server with a scripted input and clock, and cancels a call at each point where the server looks at its input. `installed_tool_refusals` causes the refusals of the commands and fails if a table has a reason that no test names. `installed_tool_session` compares the command line with both revisions. All three pass with AddressSanitizer and UndefinedBehaviorSanitizer. A run on a board of 125 MB got its run ID after 2.0 seconds and stopped after `cancel_run`. |
| Tokens | Measured with the public tokenizer `o200k_base`, because no tokenizer of each model is available. Default replies had at most 1,250 tokens, the guide 1,370 and the largest page 3,630. Another tokenizer can give more. |
| Open | The tools for edits, measurements, calculations and the KiCad proof come with the commands of their tickets. The eleven older tools keep `--report-limit-bytes`, which permits more than 8,000 tokens, and they give no run ID. |
