# Routing with Freerouting

Copperline sends the ordinary nets of a board to Freerouting 2.6.0 and checks the session that comes back. It never applies a session without this check. [ADR 0013](adr/0013-split-routing.md) gives the reason for an external router. This is the first part of ticket T16 (#68). No command uses it yet: see [What is not here](#what-is-not-here).

## Parts

| Files in `engine/src` | Function |
| --- | --- |
| `dsn_job` | The data that the router gets, and its limits |
| `dsn_write` | Write the design file (DSN) |
| `ses_read` | Read the session file (SES). Refuse each item that is not known |
| `ses_check`, `ses_geom` | Compare the session with the board. Count the missing connections |
| `freerouting_run`, `freerouting_result` | Run the router and read its result file |

The caller supplies all memory. A job, a session and the result use whole nanometres.

## What the router gets

- Generated names only: `l0` for a layer, `n3` for a net, `c1-7` for a pad. No name from the board is in the file. A net name can contain a quote or a bracket, and Freerouting gives some names a special meaning.
- Each pad at its place on the board, with its shape on each layer.
- Locked tracks and vias with the type `protect`. Freerouting does not return copper with the type `fix`, so that type would hide a change.
- Nets that the router must not change, in a class without routing. All their copper must be locked. Copperline refuses a job where it is not.
- The board outline, holes in the board, keepouts and copper zones.
- Coordinates in steps of 0.1 micrometres. The check permits a difference of 0.2 micrometres.

## What the check refuses

The board is unchanged after each refusal. The error names a reason, and the session record has the line and the net.

| Reason | The session |
| --- | --- |
| `session_locked` | Moves, changes, extends or removes a locked track or via, or puts copper of a different net on it |
| `session_net` | Has an unknown net, or new copper on a net that is not for the router |
| `session_short` | Connects two nets |
| `session_layer` | Has an unknown layer, or a track on a layer without routing |
| `session_via`, `session_width` | Has a via or a track width that is not from the net class |
| `session_outline` | Has copper outside the board outline or in a hole |
| `session_placement`, `session_pins` | Moves a footprint or swaps pins |
| `session_design`, `session_area`, `session_syntax` | Is for a different file, has a copper area, or is incomplete or not known |
| `session_limit` | Is larger than the memory of the caller |

Freerouting can join two locked tracks in line, split one, or add a short track in a pad. The check accepts this, because the copper is the same.

Copperline counts the missing connections from the copper. It does not use the count of the router. Freerouting also counts nets that it was told to ignore.

This check does not measure clearances. KiCad must check the board after the zones are filled again.

## The router process

`cp_freerouting_route` writes the files in the new directory `copperline-route.stage`, runs the router there, reads its files and removes the directory. Nothing else changes.

| Outcome | Meaning |
| --- | --- |
| `CP_ROUTER_NOTHING` | No connection is missing. The router did not run |
| `CP_ROUTER_COMPLETE` | The session is accepted and has all connections |
| `CP_ROUTER_PARTIAL` | The session is accepted. Some connections are missing |
| `CP_ROUTER_FAILED` | No safe result. The error has the reason |

A failure has one of these reasons: `router_missing`, `router_environment`, `router_start`, `router_error`, `router_crashed`, `router_timeout`, `router_output`, `router_no_result`, `router_result`, `router_result_unreadable`, `router_version`, or a session reason. After the time limit Copperline stops the router and its child processes.

The router gets three quarters of the time as its own limit. Then it can save a part of the result. On a large board it can need more than the remaining quarter, and the outcome is `router_timeout`.

The report gives the time of the router process and the time of Copperline separately.

### Offline

Freerouting 2.6.0 has no offline setting. The setting `offline_mode` in its current documentation is newer. Copperline does this:

- `disable_analytics` stops the usage data. It is in the settings file and on the command line.
- Freerouting always asks a server for a newer version. No setting stops that. The proxy address `127.0.0.1:9` points to this computer and a port without a service, so the request fails here.
- Environment variables have priority over the settings file. Copperline refuses to start the router when one of these is set: `FREEROUTING__NETWORK__PROXY_URL`, `FREEROUTING__NETWORK__NO_PROXY`, `JAVA_TOOL_OPTIONS`, `JDK_JAVA_OPTIONS` or `_JAVA_OPTIONS`.

A trace of the system calls on Linux showed connections to `127.0.0.1:9` only.

### Version

Copperline refuses a result from a different version (`router_version`). It does not check the hash of the program file. The native programs of the release need no Java. The jar needs Java 25.

These are the SHA-256 values on the [release page](https://github.com/freerouting/freerouting/releases/tag/v2.6.0), read on 2026-12-23. We did not download these files, so we did not confirm the values.

| File | SHA-256 |
| --- | --- |
| `freerouting-cli-2.6.0-linux-x64.tar.gz` | `dafccebde17577c6752e755eaba40504a6b37df03842b57be8b1bc9d17132445` |
| `freerouting-cli-2.6.0-linux-arm64.tar.gz` | `fdbe82a36a1ae1e937819670630cfb5d05e6844850afc0144792e5d6c4ca9ab5` |
| `freerouting-cli-2.6.0-macos-arm64.tar.gz` | `3ddca95100520dcb8390e88c6b35ea0609a33e58c4c1892cc78f37f7a645ff5e` |
| `freerouting-cli-2.6.0-macos-x64.tar.gz` | `f10fc56f6a3683a1de179707713e6604da7422ab0b9d16ba53b10a4d7c763ee5` |
| `freerouting-cli-2.6.0-windows-x64.zip` | `2a93b1521468a2c8f27dadd2ac891b831448968e1ab8d5d3cf390d73b7fec263` |

## Test with the real router

The normal tests use a stub program, so they need no router. To test with Freerouting, use the absolute path of its command line program and an empty directory:

```sh
copperline-router-tests /opt/freerouting/freerouting-cli fixtures/router /tmp/router-work real
```

On 2026-12-23 we ran the Java build of 2.6.0 from Maven Central on Linux. The native programs were not run.

| Board | Limit | Result | Router | Copperline |
| --- | --- | --- | --- | --- |
| Test board, 8 pads | 60 s | Complete, 3 connections | 3.5 s | 4 ms |
| 72 pads, 4 layers, random nets | 60 s | Complete, 48 connections | 49 s | 4 ms |
| 1,152 pads, 4 layers, random nets | 60 s | Partial, 238 of 799 connections | 49 s | 32 ms |
| The same board, 1,949 locked tracks and 798 locked vias | 60 s | Partial, 73 of 593 connections | 50 s | 271 ms |
| 1,152 pads | 8 s | `router_timeout` | 8 s | 8 ms |

The times of Copperline are from a build with sanitizers. The boards have random nets, which are harder than a real board. Do not use these numbers as a benchmark.

## What is not here

| Missing | Waits for |
| --- | --- |
| Make a job from a KiCad board | The board index, T2 (#54) |
| Time limits of more than 60 seconds, a stop request and an empty environment | The process runner, T3 (#55) |
| Apply the accepted tracks to a board | Board edits, T10 (#62) |
| Check clearances after routing | KiCad proof, T3 (#55), and copper geometry, T6 (#58) |
| A command and the report for a user | The parts above |
