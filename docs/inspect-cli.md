# Inspection CLI

The first production slice is the read-only `copperline inspect` command. It inspects one local KiCad 10 project and reports the project inventory, a selected part or net, and the resolved KiCad toolchain.

`copperline` is portable ISO C11. Platform operations live in the Windows and POSIX adapters. The command needs no Python runtime, network connection, running KiCad GUI or board file. It does not write project files, recorded profiles or official library files. It does not generate symbols.

## Command

```text
copperline inspect <project-dir-or-file> [--part REF] [--net NAME]
copperline inspect --circuit-json <file>
copperline --version
copperline --help
```

`<project-dir-or-file>` is a directory with one `.kicad_pro` file, a `.kicad_pro` path or a `.kicad_sch` path. A `.kicad_sch` path uses the sibling `<name>.kicad_pro` and expects a hierarchical root named `<name>.kicad_sch` inside the same canonical directory.

A `.kicad_pcb` file is a board. The command then writes [the board report](kicad-board-format.md#commands) and accepts other options: see [the questions about a board](kicad-board-format.md#questions-about-a-board).

`--part` and `--net` are optional and mutually exclusive. `--part REF` selects a placed component by reference. `--net NAME` selects a net label name. A query that matches nothing is a successful inspection with `"found": false`.

`--circuit-json <file>` is an exclusive offline mode. It reads one prebuilt Circuit JSON file, imports the documented subset and writes the `copperline.circuit-json.v1` report with operation `inspect_circuit_json`. It does not require KiCad, launch a subprocess, use the network, open a board file or write project, input or temporary files. It cannot be combined with a project path, `--part` or `--net`. See [Circuit JSON](circuit-json.md) for the subset, graph, report schema, limits and error reasons. Argument usage errors keep the existing `copperline.inspect.v1` usage error report.

The command writes one compact JSON document to standard output and writes no progress text to standard error.

## Adapter profile

The versioned adapter is `kicad`, adapter version `1`, profile ID `kicad-10`.

| Item | Value |
| --- | --- |
| Report schema | `copperline.inspect.v1` |
| Recorded profile schema | `copperline.toolchain.v1` |
| Tested KiCad CLI version | `10.0.9`, and `10.0.8` as an older release |
| Tested KiCad builds | `10.0.9+dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3` and `10.0.8+e432beac2668303194ba2040274f9e5efe773fc0` (official builds), `10.0.9+0000000000000000000000000000000000000000` and `10.0.8+0000000000000000000000000000000000000000` (Ubuntu 24.04 KiCad PPA package builds) |
| Schematic format identifier | `20260306` |
| Symbol library format identifier | `20251024` |
| Footprint format identifier | `20260206` |
| Library table format identifier | `7` |
| Supported operations | `inspect_project`, `inspect_sheets`, `inspect_part`, `inspect_net` |

The adapter checks these identifiers directly. It never derives a format identifier from a release number. Electrical and layout logic receive no release comparison.

The four listed builds are `supported`. The hosted checks run the real KiCad tests on `10.0.9` only. A `10.0.9` or `10.0.8` CLI with another source commit is reported as `unverified_build` and is not supported. Another version is `unsupported`. Automatic selection never selects an unsupported or unverified build, and never selects the newest release.

## Trusted machine settings

Paths in settings are trusted machine settings. They never come from design input.

| Setting | Rules |
| --- | --- |
| `KICAD_CLI` | Absolute path to a readable executable. An explicit valid executable overrides the recorded profile and automatic selection for a read-only preview. A missing or invalid value produces an environment error. |
| `KICAD_SHARE` | Absolute path to a trusted `share/kicad` library directory. Copperline reads this directory in place of the own libraries of each discovered installation, and it checks and records these libraries. It does not remove the [protection](#commands-that-need-the-complete-search) of the own libraries. |
| `COPPERLINE_KICAD_TIMEOUT_MS` | Decimal subprocess timeout from `100` to `60000` milliseconds. Default `10000`. |

Discovery scans canonicalized executable paths and removes duplicates. It scans `PATH` entries and these default locations:

- Windows: `%ProgramFiles%/KiCad/bin/kicad-cli.exe` and `%ProgramFiles%/KiCad/<version>/bin/kicad-cli.exe`.
- POSIX: `/usr/bin`, `/usr/local/bin`, `/opt/kicad/bin`, `/snap/bin` and `/Applications/KiCad/KiCad.app/Contents/MacOS`.

The search of `PATH` has these rules:

- It reads at most 1,024 entries and 32,766 bytes. Windows does not give a program a longer value. Another program can start Copperline with a longer `PATH`, and this is above the limit. Near this length, Windows does not start a program that needs a library from `PATH`, for example a debug build of Copperline. The Windows program of a release needs none. The Windows PC that showed the need has 85 entries with 42 characters on average.
- Above a limit, the command stops with `limit_exceeded`, because an entry that was not read can have another KiCad. Set `KICAD_CLI`, or remove entries from `PATH`.
- With a valid `KICAD_CLI`, only [some commands](#commands-that-need-the-complete-search) stop above a limit.
- An empty entry does not count. A relative entry, an entry that does not exist and an entry of 1,024 bytes or more count, but the search ignores them. Equal entries also count, and they give one candidate. On Windows, the search removes spaces and double quotes at both ends of an entry.
- Each entry is one request to the file system. On a Windows 11 computer, 1,024 local entries need about 30 ms. The first request to a server that does not answer needed 21 seconds there, and Windows then remembered the result for the other entries of that server. If the search is slow, remove such an entry from `PATH`. `KICAD_CLI` does not prevent this search.

### Commands that need the complete search

These commands stop with `limit_exceeded` above a limit, also with a valid `KICAD_CLI`, because they protect the libraries of each installation:

- `roundtrip` of a project, `generate schematic`, `eval` for a preview of a project or of a [board](board-edits.md#save-to-the-project), and `upgrade` do not write into these libraries. If `TMPDIR`, `TMP` or `TEMP` names a directory in them, the commands for a project also stop with `invalid_destination`, because KiCad can make its temporary files there. The search asks each KiCad for its version before that, and KiCad then leaves its empty directory `org.kicad.kicad` in the directory for temporary files. This is also so for a command that only reads.
- `check schematic`, `check upgrade`, `generate expectation` with `--project` or `--findings-from`, `generate review`, `generate bom`, `simulate circuit`, `simulate variation` and [`check board`](board-proof.md#original-files) make a private copy of the project, and do not write this copy into these libraries. The copy is in the directory for temporary files.

`simulate system` does not use KiCad, so none of these limits stops it, and it also works without KiCad. Before it makes a directory, it looks for installations with the same search, but it starts no KiCad. If it knows that `--output` or the directory for temporary files is in the libraries of an installation, it stops with `invalid_destination`. **After an incomplete search, it can miss a library and then make its directories there.** `simulate circuit` and `simulate variation` examine `--output` in the same way.

Use a shorter `PATH`, or remove installations from it. On Windows, a standard KiCad directory that cannot be read also stops them, with `unreadable_directory`. One exception is `upgrade` with a valid `KICAD_CLI`: it can continue and end with exit 0. With `KICAD_CLI`, all other commands continue, for example `inspect`, `eval --apply`, `eval <board.kicad_pcb> --compare`, `generate expectation <plan.json>` and `relayout`. The tools of the [MCP server](mcp-server.md) have the same rules as their commands: `edit_board` as `eval` and `prove_board` as `check board`. `eval --apply` writes only into the project and into the directory `<project>.copperline` beside it.

The protected libraries are the directory of `KICAD_SHARE`, and for each `kicad-cli` that the search found the directories `../share/kicad`, `../SharedSupport` and `../Resources/kicad` beside its directory. Such a directory counts only if it has at least one of the directories `template`, `symbols`, `footprints` and `3dmodels`, or if Copperline cannot examine this. Each KiCad has one, also without its library packages. Everything below these directories is protected too. For a link, these are the directories beside the link and beside the real program. The name of the directory of the program does not matter. A program without such a directory, for example a script or a shim of Scoop, protects nothing and stops nothing. On Linux, `~/.local/share/kicad` is the data directory of the user and is beside `~/.local/bin`. KiCad keeps its directories one level lower there, for example `10.0/projects`. So a link or a script in `~/.local/bin` does not stop a command for a project in that directory, unless the user put one of these four directories directly into `~/.local/share/kicad`. `KICAD_SHARE` names its directory, so that one is always protected.

The installed library tables can only add directories: the libraries that are behind a link. A table that is absent, that cannot be read or that has the format of KiCad 7, 8 or 9 adds nothing and stops nothing. So an older KiCad can be beside the KiCad that Copperline uses, and its share directory is protected. A protected directory or a library that is there but that Copperline cannot examine, for example a library link without a target, stops these commands with `invalid_destination`, or `invalid_preview` for `eval`. A `3dmodels` link without a target adds nothing.

These libraries are not protected:

- Libraries of a KiCad that the search does not find: it ignores a relative entry of `PATH` and a directory that the user cannot open, and it uses the variable `ProgramFiles`.
- Libraries of the real program behind a script or a shim, if neither `PATH` nor a setting names that program or its libraries.
- The libraries beside a second link to the same program. The search keeps one entry for each real program, with the first link that it finds.
- The libraries beside a link to a program, if the entry of `PATH` ends with `..` after another name, for example `<directory>/bin/sub/..`.
- A library behind a link, if the table that names it cannot be read.
- The place of `--output` for `generate review`, `generate bom`, `generate expectation`, `generate constraints`, `generate handoff`, `relayout`, `import part`, `inspect view` and `export placement`, and the place of `--copy` for `roundtrip` of a board. These commands can only make a new file or directory there. An existing one stays as it is, and the reason is `destination_exists` (`output_exists` for `import part` and `export placement`).

When `KICAD_SHARE` is unset, the library root is derived from the executable location. `<root>/bin/kicad-cli` maps to `<root>/share/kicad`. The macOS application bundle prefers `Contents/SharedSupport` when it contains both required library tables and both stock entries. It falls back to `Contents/Resources/kicad` when `SharedSupport` is absent, is not a directory, or lacks a required table or stock entry. If neither directory is usable, it keeps `Contents/SharedSupport` so library validation still fails closed. An explicit `KICAD_SHARE` bypasses derivation for the libraries that Copperline reads.

## Selection rules

1. Validate trusted settings, project location and `copperline-toolchain.json` when present.
2. Probe each candidate with `kicad-cli version --format plain` and `kicad-cli version --format commit`. Each probe uses the bounded subprocess timeout and stdout capture budget.
3. If `KICAD_CLI` is a valid explicit executable, select it with `selection_reason: "machine_setting"`. It must be supported and have usable libraries. This is the explicit read-only preview override. A limit of the search does not stop this selection.
4. Otherwise, when `copperline-toolchain.json` is present, select the one installation that matches the recorded exact build and both recorded library fingerprints, with `selection_reason: "recorded_profile"`.
   - No matching installation gives reason `recorded_missing`.
   - A matching build with a different library fingerprint gives reason `library_mismatch`.
   - More than one match gives reason `ambiguous_toolchain`.
5. Otherwise, select the one compatible supported installation with `selection_reason: "single_available"`.
   - More than one compatible installation gives reason `ambiguous_toolchain`.
   - No compatible installation gives `missing_library`, `unsupported_version`, `probe_failed` or `missing_cli` as applicable.
   - On Windows, an unreadable standard installation directory during discovery gives reason `unreadable_directory`. POSIX discovery checks fixed executable paths and does not set `scan_error`, so POSIX does not report `unreadable_directory` for an inaccessible standard path.

Recovery text tells the operator how to correct the environment. The command never changes project files or global settings. Missing installations never become a missing-part result.

## Recorded profile

Store the portable profile in the project root as `copperline-toolchain.json`. It contains no executable or library paths.

```json
{
  "schema": "copperline.toolchain.v1",
  "adapter": "kicad",
  "profile_id": "kicad-10",
  "build": {
    "version": "10.0.8",
    "commit": "e432beac2668303194ba2040274f9e5efe773fc0"
  },
  "libraries": {
    "symbols": { "fingerprint": "fnv1a64:017782bc0b8fe57c" },
    "footprints": { "fingerprint": "fnv1a64:ac4e8c6b11d70a54" }
  }
}
```

Profile validity requires a well-formed `X.Y.Z` version and a hexadecimal commit, not a tested build. For example, a well-formed profile that records `10.0.10` with a commit is valid input: without an override it reports `recorded_missing`, and with a supported explicit `KICAD_CLI` it can be inspected without changing the profile. The tested-build requirement applies when selecting a build. The profile must be a regular file inside the project root. Unknown extra fields are ignored for forward compatibility. Invalid JSON, missing fields, duplicate keys for queried fields, an unsupported schema or malformed build or fingerprints are invalid input (exit `2`).

## Library checks and fingerprints

For each supported candidate, the adapter checks the official symbol and footprint libraries before the project is inspected. It checks two template tables and two known stock entries:

| Set | Table | Stock entry |
| --- | --- | --- |
| Symbols | `template/sym-lib-table` | `symbols/Device.kicad_sym`, requiring `(symbol "R"` |
| Footprints | `template/fp-lib-table` | `footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod`, requiring `(footprint "R_0603_1608Metric"` |

Each table and stock entry must be a regular file and a structurally complete S-expression document. The table format must be `7`. Symbol format must be `20251024` and footprint format `20260206`.

The library fingerprint is FNV-1a 64-bit over the exact bytes of the template table followed immediately by the exact bytes of the stock entry. Initial state is `14695981039346656037` (`0xcbf29ce484222325`). The prime is `1099511628211` (`0x100000001b3`). Each byte XORs into the state and then multiplies it modulo 2^64. Output is lowercase `fnv1a64:` followed by 16 hex digits.

The redistributable synthetic fixture produces:

- `fnv1a64:017782bc0b8fe57c` for symbols.
- `fnv1a64:ac4e8c6b11d70a54` for footprints.

Library statuses are `ok`, `missing`, `unreadable`, `empty`, `format_mismatch`, `sample_missing` and `limit_exceeded`. A missing or unreadable library produces exit `7`. The command does not generate substitute symbols.

## Machine-readable result

The top-level schema is `copperline.inspect.v1`. Success has `"ok": true`; failure has `"ok": false` and an `error` object. `toolchain` is reported on success and on failure. Both documents contain `"operation": "inspect"`.

### Success fields

| Field | Content |
| --- | --- |
| `schema` | `copperline.inspect.v1` |
| `ok` | `true` |
| `operation` | `inspect` |
| `project` | `name`, canonical `directory`, `project_file`, `project_version` from `meta.version`, `schematic_format`, `root_sheet`, `sheet_count`, `parts_count`, `nets_count`. `sheet_count` and `parts_count` count every instance of a sheet file that is used more than once. `nets_count` counts different label names in the project. It is not the number of electrical nets: the same local label in three sheet instances is one name but three nets |
| `sheets` | Ordered inventory: `index`, `name`, `file`, `uuid` (instance UUID), `file_uuid`, `page`, instance `path`, `parent_index`, `format_version` |
| `selection` | `null` without a query; otherwise the part or net object described below |
| `toolchain` | Toolchain report described below |
| `summary` | One concise human-readable summary line |

Part selection fields: `kind: "part"`, `query`, `found`. When found: `reference`, `value`, `library_id`, `footprint`, `unit`, `uuid`, `sheet_index`, `sheet`, `sheet_file`. `value` is the stored text. KiCad resolves a text variable such as `${NAME}` for each instance; this command does not.

Net selection fields: `kind: "net"`, `query`, `found`, `occurrence_count`, and `occurrences` with `sheet_index`, `sheet`, `file` and `kind` (`local_label`, `global_label`, `hierarchical_label` or `power`). A label in a sheet file that is used more than once has one occurrence for each instance.

### Toolchain fields

| Field | Content |
| --- | --- |
| `adapter`, `adapter_version`, `profile_id`, `report_schema` | Versioned adapter identity |
| `timeout_ms` | Effective subprocess timeout |
| `recorded` | `null` or the recorded `schema`, `adapter`, `profile_id`, `build` (`version`, `commit`, `exact_build`) and `libraries` (`symbols.fingerprint`, `footprints.fingerprint`) |
| `available` | Candidate objects discovered during this invocation, sorted by canonical executable path. With `KICAD_CLI`, the list is not complete if the search reached a limit |
| `selected` | The selected candidate object or `null` |
| `selection_reason` | `recorded_profile`, `machine_setting`, `single_available`, or empty when nothing was selected |
| `supported_operations` | Versioned list of supported operation identifiers |
| `formats` | `schematic`, `symbol`, `footprint`, `library_table` identifiers |

Candidate fields: `cli`, `library_root`, `source` (`path`, `standard_root` or `machine_setting`), `explicit`, `exists`, `probe_failed`, `timed_out`, `version`, `commit`, `exact_build`, `compatibility` (`supported`, `unsupported`, `unverified_build`, `timeout`, `probe_failed` or `missing`), `supported`, `compatible`, `libraries_checked`, `recorded_match`, `selected`. When `libraries_checked` is true, `libraries` has `symbols` and `footprints` objects: `status`, `root`, `table`, `sample_id`, `sample_path`, `sample_bytes`, `table_format`, `sample_format`, `table_format_ok`, `sample_format_ok`, `sample_found` and `fingerprint` (or `null`).

### Error fields

`error` has `category`, `code`, `reason`, `message` and `recovery`. `recovery` is always non-empty and actionable. Categories map to exit codes:

| Exit | Category | Meaning |
| --- | --- | --- |
| `0` | — | Success |
| `1` | — | Internal error or output write failure, including a stdout pipe without a reader |
| `2` | `invalid_input` | Missing or invalid project, profile, sheet, query, limit or usage |
| `4` | `unsupported_format` | Schematic format identifier is not in the active adapter profile |
| `5` | `external_tool_failure` | A discovered or explicit `kicad-cli` probe failed or returned malformed output |
| `6` | `timeout` | A `kicad-cli` subprocess exceeded the timeout budget |
| `7` | `environment` | Missing CLI, invalid setting, unsupported version, ambiguous installation, missing/unreadable/mismatched library or recorded build unavailable |

Precedence: usage errors (`2`) are reported before any file or tool access. Missing project or profile errors (`2`) are reported before tool discovery. Toolchain environment errors (`7`, `5`, `6`) are reported before schematic sheet inspection. A project directory that cannot be listed reports invalid input with reason `unreadable_project`; on Windows, an unreadable standard installation directory reports environment error `unreadable_directory`. POSIX discovery checks fixed executable paths and does not set `scan_error`, so it has no `unreadable_directory` outcome. Approximate wording of messages can change; `code`, `category`, `reason` and the schema fields are stable.

For `--circuit-json <file>`, the report schema is `copperline.circuit-json.v1` and `operation` is `inspect_circuit_json`; its graph and error fields are defined in [Circuit JSON](circuit-json.md#machine-readable-report). It uses only exit `0` success, `2` invalid input without a graph, and `1` output write failure. It never consults KiCad settings or discovery.

## Budgets and validation

All budgets are fixed storage limits. Validation stays active in release builds. There is no recursion, variable-length array or critical-path dynamic allocation. Checks stop at the first exceeded budget with exit `2` and reason `limit_exceeded`, or with exit `7` for a library read budget.

| Budget | Value |
| --- | --- |
| Canonical path | 1024 bytes |
| Environment value, without `PATH` | 8192 bytes |
| File name, footprint, UUID, version, commit | 128, 192, 64, 32, 64 bytes |
| Reference, value, label name, sheet name, title | 512 bytes each. This is 127 characters of any script |
| Library ID | 256 bytes |
| Instance path, sheet file path | 512 bytes each |
| Error message, summary | 512 bytes each |
| Recovery text of an error | 1,023 bytes |
| `.kicad_pro` read | 65536 bytes |
| Schematic sheet read | 16777216 bytes, maximum 256 sheets |
| Recorded profile read | 8192 bytes |
| Library template table read | 262144 bytes |
| Stock symbol or footprint read | 8388608 bytes |
| JSON nesting | 32 levels |
| S-expression nesting | 32 levels; symbol/sheet instance nesting 15 levels |
| S-expression tokens in one sheet | 4194304 |
| JSON tokens, and S-expression tokens in one library file | 262144 |
| Inventory | 2048 parts, 16384 labels, 1024 unique nets |
| Candidate installations | 8 candidates from 16 discovered paths |
| Directory scan names | 128 entries |
| `PATH` in the search for KiCad | 32,766 bytes and 1,024 entries that are not empty |
| Subprocess arguments | 16 arguments including `argv[0]` |
| Subprocess stdout capture | 256 bytes |
| Subprocess command line (Windows) | 8192 bytes |
| Subprocess timeout | 100 to 60000 ms; default 10000 ms. The design rules check of a board has 30 times this value |

Name budgets are buffer capacities that include the terminating null byte, so the longest accepted name is one byte below the listed value. A text that is too long gives `limit_exceeded`. It is never cut. Project file names and directory entry names use the 128-byte name budget. The buffers are static. They have about 1 GB of address space, and the system gives memory only for the part that a project uses. The subprocess argument budget counts `argv[0]`: a NULL-terminated vector of up to 16 arguments is accepted, and a 17th argument fails closed before launch.

Sheets must stay inside the canonical project root. Relative sheet names reject `..`, absolute paths, backslashes, drive or colon syntax, and any canonical resolution outside the root. The project file and recorded profile must also resolve inside the project root. The opened file handle is confined to the canonical root, so escaping symlinks or junctions, directories and devices are rejected as unreadable. Invalid UTF-8, control characters in names, malformed S-expressions, missing required fields and duplicate keys for queried JSON fields are rejected.

The Windows adapter launches `kicad-cli` without a shell, places it in a kill-on-close job object, captures stdout in a temporary file and terminates the job on timeout. The POSIX adapter uses `posix_spawn` without a shell, a new process group, a temporary capture file and settles the owned process group before returning a probe result. The kill repeats for at most 5 seconds and 1048576 `/proc` entries, and a check after the reap follows. On Linux, this check scans `/proc` with an 8192-entry scan cap, a 65536-entry total work budget across retries and a 500 ms retry window; an exhausted or unreliable scan fails closed as a failed probe instead of reporting success. Temporary capture files are outside the project and library trees, and containment compares canonical paths.

On POSIX, every `copperline` command catches SIGPIPE, so an output pipe without a reader gives exit `1`. The engine does not ignore the signal, because `kicad-cli` would inherit that. The child receives the SIGPIPE disposition of the caller.

SIGHUP, SIGINT, SIGQUIT and SIGTERM stop a running `kicad-cli` and its process group, and then the command ends by that signal. The command repeats the kill until no process of the group runs, because a process that starts during a kill can escape it. This usually takes some milliseconds, and at most about 6 seconds on a machine that stalls. An ignored signal stays ignored. SIGKILL cannot be caught, so a running `kicad-cli` then continues until it ends by itself.

## Texts

These rules apply to `inspect`, `roundtrip` and the MCP tools.

- **Input.** A text of a project is valid UTF-8. An invalid byte, an overlong form, a surrogate and a value above U+10FFFF are refused with `malformed_sheet` or `invalid_json`. A name must not contain a control character (U+0000 to U+001F, U+007F to U+009F). A `Value` can contain a tab and a line end, because KiCad permits them.
- **Escapes.** KiCad writes `\"`, `\\`, `\n` and `\r` in a sheet. The reader decodes them, and an edit writes them.
- **Comparison.** Names are equal only if their bytes are equal after decoding. There is no Unicode normalization: `é` as one character and `e` with a combining accent are two names. KiCad 10 also makes two nets of them. Upper case and lower case are different.
- **KiCad name escapes.** KiCad writes `/` in a label name as `{slash}`. `inspect` reports the text of the file and does not change `{slash}`. A net in the netlist of KiCad also has the path of its sheet before the name.
- **Reports.** A report is valid UTF-8 JSON. A character without a visible mark, a blank that is not a space, and a character that changes the direction of the text are written as `\u` escapes, for example `\u202e`. A JSON parser gives the original text. A person who reads the report sees the escape.
- **Paths.** On Linux and macOS, a path can contain each UTF-8 character except a control character and `"`. On Windows, the command line and the paths use ASCII only. Other characters are refused before the command does anything. Texts in the files have no such limit on Windows.
- **KiCad.** `kicad-cli` cannot open a file whose name is not ASCII if the locale has no UTF-8. For `roundtrip --convert` with such a sheet, set a UTF-8 locale, for example `LC_ALL=C.UTF-8`.

## Redistributable fixture

`fixtures/inspect-mini/` contains a two-sheet hierarchical project with no board file:

- Project version `3`, root schematic format `20260306`.
- Root sheet `inspect-mini.kicad_sch` and child sheet `power.kicad_sch`.
- Parts `R1` (`10k`) and `R2` (`4k7`).
- Nets `VCC`, `SIGNAL` and `GND`; `VCC` has a global label and a hierarchical label.

`fixtures/synthetic-kicad/share/kicad/` provides a minimal redistributable library layout for toolchain failure tests. `fixtures/toolchain-recorded.json` records the synthetic fingerprints for relocation and K1 tests.

## Verification target

The root `CMakeLists.txt` builds `copperline_core`, the `copperline` executable, the test stub and platform fault unit tests (`unit_posix_faults` on POSIX and `unit_win32_faults` on Windows). `copperline_core` compiles the shared JSON scanner, Circuit JSON importer, graph, inspection and report writer once. CTest registers the mandatory `json_scan_unit`, `circuit_json_focused`, `circuit_json_inspect`, `circuit_builder_contract` and `installed_circuit_json` cases. `installed_circuit_json` exercises the installed `copperline inspect --circuit-json <file>` command with redistributable fixtures and no KiCad dependency. The fault unit tests include the subprocess argument boundary and Circuit JSON file failure cases. `COPPERLINE_REAL_KICAD_TESTS` defaults to `AUTO`: it enables the installed real-library CTest cases when a tested KiCad 10.0.9 CLI build commit is found, and otherwise configures synthetic-only tests and reports that hosted real-KiCad evidence is still required. Set `ON` to require a tested KiCad 10.0.9 build, as the production job does, or `OFF` for a synthetic-only development build. `COPPERLINE_KICAD_CLI` and `COPPERLINE_KICAD_SHARE` may point at the tested executable and share directory. The real-KiCad test asserts the exact build observed by the CMake probe.

`cmake --install` installs the CLI to `CMAKE_INSTALL_BINDIR` (default `bin/`). CTest uses a private random fixture directory with setup and cleanup cases to install and remove the CLI outside the build and source trees. Named mandatory cases cover synthetic inspection, offline Circuit JSON inspection, both tested build commits, real KiCad inspection, input preservation, S6 environment failures, K1 recorded and ambiguous selection, malformed input, path escapes, limits, unsupported format, timeout and external tool failure. The separate round-trip cases, adapter upgrade command and K2/K3 evidence are listed in [the round-trip CLI reference](roundtrip-cli.md#redistributable-fixtures-and-verification-target).

`.github/checks/production-evidence.cmake` records the candidate revision, command, installed executable hash, CTest executable binding, test report hash and JUnit report, then requires all mandatory cases to run once and pass for the bound executable. `.github/checks/production-evidence-test.cmake` proves the gate fails for a missing executable, zero tests, a missing or skipped mandatory case, a failed case, stale evidence, absent evidence, an executable binding mismatch and stale gate-result reuse. `verify.sh` runs the production build, install, clean-directory smoke test, CTest cases, evidence gate and failure proofs.

## Tested build data and verification extensions

- **Tested build profile data:** the default tested build list comes from `profiles/kicad-10-builds.json` (schema `copperline.kicad-builds.v1`). `version` and `builds` are the newest tested release, and `earlier` lists the older releases that stay supported. `engine/cmake/CopperlineProfile.cmake` validates the schema, versions and 40-hex commits and generates `copperline_build_profile.h`. `COPPERLINE_KICAD_BUILDS_FILE` may point at a reviewed candidate profile. Adding a reviewed commit in profile data joins the tested build list without editing engine code (K2). A successful version probe of an unlisted commit still reports `unverified_build` and cannot select it. `unit_profile_data` covers valid, missing, malformed, duplicate and length-boundary data.
- **Mandatory evidence:** `check-junit.cmake` rejects empty reports, zero tests, count mismatches, absent reports, missing, skipped, duplicate or failed mandatory cases. `unit_junit_check` retains failure proofs. `required_cases.cmake` is the shared mandatory list for POSIX and Windows.
- **Bounded parser fuzzing and replay:** `engine/tests/fuzz_parsers.c` is a bounded 1 MiB harness. Its original nine modes cover JSON project/profile, schematic/header S-expressions, adapter version/commit parsing and the library streaming validator. The two modes added for ticket #5 cover the shared JSON scanner (`json-scan`) and the Circuit JSON importer (`circuit-json`). The mode added for ticket #6 covers the bounded requirements loader (`requirements-json`, `cp_requirements_load`). `engine/fuzz/corpus/` contains the redistributable replay corpus, including past parser failures, valid and invalid JSON, and Circuit JSON type-classification, unit-mapping and rejection seeds, and requirements documents. Ticket #8 adds five modes: `part-record`, `part-binding`, `klib-table`, `klib-symbol` and `klib-footprint`. Ticket #24 adds `mcp-message`. Ticket #10 adds `stock`. Ticket #11 adds `reference-design` and `reference-binding`. Ticket #9 adds `part-import`. Ticket #12 adds `schematic-plan`, `schematic-manifest` and `schematic-sheet`. Ticket #14 adds `relayout-sheet`. Ticket #17 adds `sheet-merge`. Ticket #18 adds `rail-model`. Ticket #19 adds `stress-model`. Ticket #20 adds `circuit-bench`, `spice-model` and `spice-raw`. Ticket #21 adds `system-scenario`, `system-model`, `system-variables` and `system-series`. Ticket #22 adds `constraint-model`. Ticket #23 adds `variation-study` and `variation-samples`. Ticket #25 adds `review-json` and `decision-json`. Ticket #15 adds `drawings-sheet` and `drawings-facts`. Ticket #16 adds `netlist-xml`, `rules-json`, `expectation` and `sheet-marks`. `fuzz_replay` requires all forty-seven modes and a non-empty corpus for each, and runs every saved case and oversized inputs; `.github/checks/engine-fuzz.sh` runs bounded AFL++ sessions for all forty-seven modes. On a disposable GitHub-hosted runner with a pipe `core_pattern`, it sets and verifies `kernel.core_pattern=core`, never disables crash detection and refuses to change a local host; `engine-fuzz-test.sh` retains the property proofs and expects 47 completed modes.
- **Coverage baseline and gate:** `engine/coverage-baseline.json` records unchanged reviewed total/per-file line and branch thresholds and a compact normalized snapshot of a Clang 18.1.3 synthetic-fixture reference export, measured in a local Ubuntu 24.04 container and not on a hosted runner, with bound provenance: revision, tree, compiler and LLVM versions, fixture set, export schema/version, export SHA-256, profile and test counts, and per-owned-source SHA-256 manifest. Fresh measurements from any toolchain or revision must meet all thresholds, the owned-source manifest, non-zero measurements and internal count/percentage consistency; they need not equal the historical snapshot. `coverage-gate.cmake` also fails on missing thresholds, missing baseline, missing or inconsistent baseline counts or percentages, baseline or source-manifest drift, missing/empty/malformed coverage, missing or zero measurements, unreviewed sources and below-threshold results. When `REFERENCE_EXPORT` and `REFERENCE_LOG` are supplied, it reconciles the baseline snapshot exactly against that reference export's per-file and total counts, rounded percentages, SHA-256 and provenance log. `engine-coverage.sh` makes the complete run. In the hosted workflow, `--part 1` and `--part 2` run the tests in two jobs, and `--merge` merges their profiles and applies the gates in the `coverage` job. The script passes the repository source root and accepts optional `COVERAGE_REFERENCE_EXPORT` and `COVERAGE_REFERENCE_LOG` together for exact reference reconciliation; `unit_coverage_gate` retains mutation proofs, including the prior `e0320b1` stale-count example, and checks the committed baseline against the owned-source list and the current source hashes.
- **Qualification foundation (K5 comparison, K2 data-only):** `.github/checks/qualify.cmake` runs the current and candidate profiles in separate workspaces using only files pinned by hash in `fixtures/qualification.json`. It records exact builds, installer hashes, library fingerprints and per-operation results for startup, symbol resolution, `inspect_project`, `inspect_sheets`, `inspect_part`, `inspect_net`, relocation and expected failure cases. It rejects missing required result mappings, unmapped adapter operations, wrong fingerprints, prerelease failures, fixture changes and unsupported claims, and records `promotion: none`. `qualification-gate.cmake` independently recomputes workspace and report hashes and rejects missing required results. `unit_qualification_gate` and `installed_qualification` cover compatible data-only candidate acceptance, wrong fingerprint, failing prerelease, missing results, tampered/unknown fixtures and K2 source-unchanged evidence. `engine-qualify.sh` runs the same redistributable-fixture comparison on GitHub-hosted runners and retains reports. This is comparison foundation evidence; #35 candidate-watch publication and the KiCad 11 API trial are not in this slice.
- **Hosted verification matrix and diagnostics:** `.github/checks/engine-matrix.sh` and `msvc-engine.ps1` build and test the owned engine on Linux GCC/Clang, macOS Apple Clang and Windows MSVC for Debug and Release with warnings as errors. `.github/checks/engine-static.sh` runs the Safety-critical clang-tidy policy and Cppcheck on owned production sources and retains logs. `engine-sanitize.sh` runs ASan plus UBSan; `engine-tsan.sh` and `engine-tsan-test.sh` record explicit TSan applicability or run TSan for threaded code; `.github/checks/workflow-policy.cmake` and `unit_workflow_policy` enforce hosted runners, read-only permissions, pinned actions, no secrets and retained diagnostic uploads. Script-mode CMake entry scripts set CMP0054 NEW so CMake 3.x and 4.x branch on quoted literals; `unit_script_policy` enforces the rule. The Windows job proves `revision-guard-test.ps1` returns 0 under the GitHub Actions pwsh wrapper while real failures still propagate. The manual Power of Ten, CERT C and MISRA-informed review is recorded in `docs/manual-review-c11.md` without a certification claim; human review remains required.
