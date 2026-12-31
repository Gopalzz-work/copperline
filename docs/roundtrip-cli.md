# Lossless round-trip CLI

The second production slice adds `copperline roundtrip`. It copies a local KiCad 10 project to a new directory and can change one supported field on a child sheet. It preserves unknown fields, order, numeric formatting, text and every unrelated byte. It uses the pinned `kicad-10` adapter and never writes the original project.

`copperline` is portable ISO C11. Platform operations live in the Windows and POSIX adapters. The command needs no Python runtime, network connection, running KiCad GUI or board file for a copy or edit. Format conversion uses the selected tested `kicad-cli` build.

For a `.kicad_pcb` board file, see [the board format reference](kicad-board-format.md). For read-only inspection, see [the inspection CLI](inspect-cli.md). This command always writes a new directory. To change a project in place with a preview, a digest and a recovery, use [`copperline eval`](edits.md). Qualification remains in issue #35.

## Command

```text
copperline roundtrip <project-dir-or-file> --copy <new-directory>
    [--edit-sheet <relative-sheet-file> --edit-ref <REF> --edit-value <VALUE>]
    [--toolchain-only | --convert]
```

- `<project-dir-or-file>` accepts the same forms as `inspect`: a directory with one `.kicad_pro` file, a `.kicad_pro` path or a `.kicad_sch` path.
- `--copy <new-directory>` is required. The parent directory must exist. The destination must not exist, and it must be outside the canonical project directory and outside the installed KiCad libraries. The check compares the [identities of the directories](schematic-generation.md#output), so a link or other letters of a path do not hide a library. [The protected libraries](inspect-cli.md#commands-that-need-the-complete-search) are those of `KICAD_SHARE` and of each installation. A library directory of an installation that is there but cannot be examined gives the same refusal (`invalid_destination`). A table that cannot be read does not. If [the search for installations](inspect-cli.md#commands-that-need-the-complete-search) reached a limit, the command knows not all libraries and refuses each destination with `limit_exceeded`, also with `KICAD_CLI`. Another directory at the path of the parent after the check gives `write_failed`. Existing paths include dangling symbolic links or reparse points. The command never replaces an existing destination, including one created concurrently, or a staging path named `<destination>.copperline-stage`. POSIX destination components are split only on `/`, so a backslash in the final component is refused instead of treated as a Windows separator. POSIX publication uses an atomic no-replace rename (`renameat2` with `RENAME_NOREPLACE` on Linux or `renamex_np` with `RENAME_EXCL` on macOS); other POSIX targets fail closed without a plain rename fallback. Windows publication fails if the destination exists.
- `--edit-sheet`, `--edit-ref` and `--edit-value` are optional together. They select the `Value` property of one placed symbol on one project sheet. The sheet file is project-relative and resolves to one unambiguous on-disk project file; a unique case-insensitive match resolves to the actual on-disk path. The reference must resolve on exactly one placed symbol, and that symbol must have exactly one `Value` property. If the hierarchy uses the sheet file more than once, the reference of any instance selects the symbol. A reference that names different symbols in different instances is refused. The file stores one `Value` for all its instances, so the edit changes every instance and the report lists each one. The edit is refused with `reference_not_unique` if another symbol or unit, in another sheet file or in another instance of the same file, has one of these references: the units of one part are separate symbols, and one edit would give one part two values. A reference that ends with `?` has no annotation and names no part. Therefore `R?` symbols, also in an instance in which the edited symbol is `R?` too, do not stop an edit that selects a part by its reference. If `--edit-ref` itself is `R?`, the edit is refused when another symbol of the project is also `R?`. Two symbols with the same reference and the same `uuid` in one instance are always refused. Several units in the edit sheet itself are refused with `invalid_target`. A power symbol is refused with `power_symbol`, because its `Value` is the name of a net and an edit would change connections. A reference that starts with `#` is always a power symbol. The new value is nonempty valid UTF-8 of at most 511 bytes. It can contain `"`, `\`, a tab and a line end, and the command writes the same escapes as KiCad. Other control characters are refused. See [texts](inspect-cli.md#texts).
- `--toolchain-only` requests a verified toolchain-only copy. It cannot be combined with `--convert` or edit options.
- `--convert` requests an explicit format-conversion copy. It cannot be combined with `--toolchain-only` or edit options.

The command writes one compact JSON document to standard output and writes no progress text to standard error. It exits `0` on success and the error exit below on refusal.

Examples:

```sh
copperline roundtrip fixtures/roundtrip-mini --copy /tmp/roundtrip-noop
copperline roundtrip fixtures/roundtrip-mini --copy /tmp/roundtrip-edit \
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k
copperline roundtrip project --copy /tmp/toolchain-copy --toolchain-only
copperline roundtrip old-project --copy /tmp/converted --convert
```

## Modes

| Mode | Request | Required source state | Result |
| --- | --- | --- | --- |
| `round_trip` | Default, or with edit options | Every sheet uses the profile format identifier `20260306` | Complete byte-exact copy, or one spliced `Value` string on the edit sheet. |
| `toolchain_only` | `--toolchain-only` | Every sheet uses `20260306` and the selected tested build and libraries are compatible | Complete byte-exact copy with a recorded `copperline-toolchain.json` for the exact selected build. Schematic and library bytes are not rewritten. |
| `format_conversion` | `--convert` | At least one sheet or local symbol library has an older format identifier and no `.kicad_pcb` board file exists | Complete copy on a separate directory. The selected toolchain upgrades the copied sheets with `kicad-cli sch upgrade` and the local symbol libraries in an older format with `kicad-cli sym upgrade`; the copy is verified against profile format `20260306` and source identities and values. |

## Lossless copy and edit

1. Validate the project, recorded profile, toolchain, project JSON and every schematic sheet with the same bounds as `inspect`. Newer formats are refused as read-only before any output. Parse project-local `.kicad_sym`, `.kicad_mod`, `sym-lib-table` and `fp-lib-table` format identifiers with the adapter. A local symbol library in an older format needs `--convert`. Malformed files, newer formats, and older footprints and tables are refused in every mode with no output.
2. Scan the complete project directory tree into a bounded file list. Any link or reparse point in the project tree, including an internal link, is refused before any output; links are never followed or copied as regular files. Any other nonregular entry is refused. Every regular file and directory is included, including project settings, rules, local libraries, library tables, hierarchy sheets in subdirectories, unrelated files and empty directories. Only the history of the project is left out and not read: the entries `.history` (written by KiCad 10 at each save) and `.git` of the project directory. The copy does not have them.
3. For an edit, read the target sheet and find the unique placed symbol whose resolved instance reference (or fallback `Reference` property) equals `--edit-ref`, seen from every instance of that sheet file. Record the reference of this symbol in each instance. Find its unique `Value` property string token. Refuse a missing or ambiguous target, a power symbol, and a reference that another symbol of the project also has. Keep these bytes: all positions of the edit refer to them. Unknown groups are skipped with the same tokenizer used for inspection.
4. Create a private staging directory next to the destination. The destination parent is opened once as a pinned directory handle; the staging root is created exclusively relative to that handle and its identity is captured from the opened root handle. Staging root permissions are owner-only (POSIX mode `0700`; Windows a protected DACL granting the current user only). Every staged directory and file is created relative to the pinned staging root handle with no-follow component traversal, so replacing the staging path never redirects writes to another tree. Copy every source file byte-for-byte. For the edit sheet, read the source again and require the bytes from step 3; a difference, for example because KiCad saved the sheet, returns exit `2`, reason `source_changed` with no output. Then replace only the bytes between the quotes of the `Value` string token with the escaped new value. Backslashes are escaped. All other bytes on that sheet, every other sheet and every project setting remain identical. The edit report and `changed_files` use the resolved on-disk relative sheet path. Source and destination handles close independently; a close failure on an edit source read, edit destination write, recorded profile read or comparison, or profile destination write returns exit `1`, category `io_error`, reason `write_failed` with no output.
5. For a toolchain-only copy, skip the source recorded profile entry and write the generated portable profile at its actual on-disk project-relative spelling. On a case-insensitive host a unique mixed-case profile spelling such as `Copperline-Toolchain.json` is updated in place and listed in `changed_files` with that spelling. On a case-sensitive host a distinct case variant stays a separate copied file and the canonical `copperline-toolchain.json` is written. If the source profile has the same bytes at the resolved path, no file is listed as changed. The rendered profile byte count is charged to the 64 MiB total output budget, whether the copy adds a new profile or replaces an existing recorded profile; crossing the limit returns exit `2`, reason `limit_exceeded` with no output.
6. For conversion, recheck the parent-relative staging root identity, then run the adapter-defined upgrade command on each copied sheet in staging. The command uses the selected tested `kicad-cli` and the bounded subprocess timeout. Restore the source `<project>.kicad_prl` bytes and actual spelling if the source had that file, or remove the KiCad-generated file if the source did not. An exact source name wins; otherwise one unique case-insensitive match is the on-disk identity on a case-insensitive host, while multiple distinct case variants on a case-sensitive host stay separate files. Before the sheets, convert and compare each older local symbol library as described [below](#format-conversion-copy-k3). Verify the converted hierarchy, profile format identifiers and semantic identities, and reuse the selected source project file for the staged load even when the directory contains another `.kicad_pro` entry. Then traverse the complete staged inventory through the pinned staging root handle without following links, compare it with the source and require every file that is not a sheet or a converted symbol library to be byte-identical. A converted library must still have the bytes that passed the comparison. Any link or reparse point, including an internal link, any other nonregular entry, unexpected tool file or directory, modified or deleted non-sheet content, or missing entry returns exit `5`, reason `conversion_mismatch`; `copy.file_count` reports the verified published regular file count. Then publish staging to the destination exclusively; an existing destination is never replaced.
7. For a copy, an edit or a toolchain-only copy, read the complete staged copy back before publication. Through the pinned staging root handle, compare each file with the bytes that were written, and the edited sheet with the kept bytes: the part before the value, the escaped new value and the part after it. The file list must be complete, without an additional file. Then load the staged project again. Each sheet, part, label, wire, bus, bus entry, connection dot and no-connect mark must be the same as in the source, with the new `Value` as the only difference. A difference returns exit `1`, category `io_error`, reason `copy_mismatch` with no output. This also finds another sheet of the source that changed its inventory during the copy. A project file without an effect on the inventory, such as the settings, is copied as it is at the time of the copy. `changed_files` comes from this comparison.
8. On any refusal or failure, remove the owned staging tree, including unexpected tool files and nested directories. The staging root device/file identity is captured from the opened handle when the directory is created. Cleanup verifies the parent-relative staging entry against that identity and traverses through pinned directory handles with no-follow identity checks. Cleanup is bounded by depth and entry count, removes links or reparse points without following them and never removes their targets or an unowned replacement root or directory. A missing, renamed or replaced staging root or an identity capture failure returns `io_error` reason `cleanup_failed` without deleting the unowned replacement; the destination remains absent and the original project stays byte-identical. If cleanup cannot finish or an identity check fails, report `io_error` reason `cleanup_failed`.

A no-op round trip emits the same bytes as the source for every file, including unknown fields, token order, numeric formatting, escapes, UTF-8 text in ignored fields and CRLF line endings. The edit path preserves those bytes by token-span splicing rather than reserialization.

## Toolchain-only compatibility (K2)

`--toolchain-only` separates a verified patch from a file conversion:

- The selected candidate must be a supported tested build with `ok` symbol and footprint libraries.
- Every source sheet must already use `20260306`. An older format returns exit `4`, category `unsupported_format`, reason `format_conversion_required`. A newer format returns exit `4`, category `unsupported_format`, reason `unsupported_format`.
- When the source has `copperline-toolchain.json`, its `profile_id` must match the adapter, its recorded release version must equal the selected build version, and both recorded library fingerprints must equal the selected installations. A changed fingerprints set returns exit `7`, category `environment`, reason `library_mismatch`. A changed release version returns exit `4`, category `unsupported_scope`, reason `not_toolchain_patch`.
- A patch is reported when a recorded profile exists with the same version, a different tested commit and the same library fingerprints.
- The copy records the exact selected build version, commit and library fingerprints in `copperline-toolchain.json`. No schematic or library file is rewritten. Without a recorded profile, the same mode records the first portable profile and still does not rewrite schematic or library bytes.

## Format conversion copy (K3)

`--convert` operates only on a new copy of the complete project:

- If every sheet already uses `20260306` and every local symbol library `20251024`, exit `4`, category `unsupported_scope`, reason `conversion_not_required`.
- If the source tree contains any `.kicad_pcb` file, matched without regard to suffix case, exit `4`, category `unsupported_scope`, reason `board_incompatible`. Phase 1 does not migrate a schematic independently of an existing board.
- Recorded profile compatibility uses the same rules as `--toolchain-only`.
- The copy includes the complete hierarchy, project settings, rules, local libraries and library tables. Only schematic sheets and local symbol libraries in an older format can change. Footprints, tables, rules, project settings and current symbol libraries are copied byte-identical.
- The selected toolchain runs the adapter-defined `kicad-cli sch upgrade` command once per sheet without `--force`. The command validates actual project-local library and table format identifiers against the profile before conversion: schematic `20260306`, symbol `20251024`, footprint `20260206` and library table `7` from `kicad-10`. Older footprints and tables, newer formats and malformed files are refused with no output. KiCad 9 and KiCad 10 use the same table version `7`.
- `kicad-cli sym upgrade` runs once for each local symbol library in an older format, for at most 16 libraries of at most 4 MiB. Copperline reads the result and compares it with the library before the conversion: the same symbols, and in each one the same fields with their values and positions, the same units, graphics and pins, and the same statements. Only these changes of the format are permitted: new statements with their default value, a new empty field, another place and form of `hide`, and an empty text for `~` as the data sheet, pin name or pin number. Another change returns exit `5`, reason `conversion_mismatch`, and the message names the library and the symbol. An older form that Copperline cannot compare gives the same result. Without the new format, the reason is `conversion_incomplete`.
- The staged copy is reloaded. Every sheet must use schematic format `20260306` with the same sheet count. An order-independent digest of sheet names, files, UUIDs, file UUIDs, pages and instance paths; part references, values, library IDs, footprints, UUIDs and units; label kinds and names; and the position and UUID of each wire, bus, bus entry, connection dot and no-connect mark must match the source. Positions are compared in units of 0.0001 mm, because KiCad can write a number in another form. A missed format change returns exit `5`, reason `conversion_incomplete`. A changed identity or value, changed or deleted non-sheet content, missing entry, or unexpected tool file or directory returns exit `5`, reason `conversion_mismatch`. Both remove the staging tree and leave the original unchanged.
- Newer source formats stay read-only. There is no downgrade path.

## Machine-readable result

The top-level schema is `copperline.roundtrip.v1`. Both success and error documents contain `"operation": "roundtrip"`. The versioned `kicad-10` adapter owns the tested builds, format identifiers and the `kicad-cli sch upgrade` and `kicad-cli sym upgrade` command vectors. The `supported_operations` list in the existing `inspect` report remains the read-only inspection operation list; the round-trip operation names are the modes in this document.

### Success fields

| Field | Content |
| --- | --- |
| `ok` | `true` |
| `mode` | `round_trip`, `toolchain_only` or `format_conversion` |
| `project` | `name`, canonical `source_directory`, canonical `copy_directory`, `project_version`, root `schematic_format`, `sheet_count`, `parts_count`, `nets_count` (number of different label names, not electrical nets; see [the inspection CLI](inspect-cli.md#success-fields)) |
| `copy.file_count` | Number of regular files in the published copy |
| `changed_files` | Sorted project-relative paths whose output bytes differ from the source or that are new; empty for a no-op copy |
| `formats` | Validated format identifiers of the copy: `schematic`, `symbol`, `footprint`, `library_table` (profile identifiers when no local file of that kind exists) |
| `toolchain` | `adapter`, `adapter_version`, `profile_id`, `recorded` (`null` or `schema`, `adapter`, `profile_id`, `build`, `libraries`), `selected` (`null` or `cli`, `library_root`, `source`, `version`, `commit`, `exact_build`, `compatibility`, `symbols_ok`, `footprints_ok`, `symbols_fingerprint`, `footprints_fingerprint`), `selection_reason` |
| `edit` | `null`, or `sheet` (resolved on-disk relative path), `reference`, `property` (`Value`), `old_value`, `new_value`, `instance_count` and `instances`. Each instance has `sheet_index`, `sheet` (sheet name), `path` (instance path) and `reference`. More than one instance means that the edit changes all of them; the `summary` also states the number. |
| `compatibility` | `target_profile`, `selected_build`, `recorded_build` (`null` or `version+commit`), `format_change`, `formats_unchanged`, `libraries_unchanged`, `patch` |
| `conversion` | `required`, `performed`, `source_schematic_formats`, `target_schematic_format`, `converted_sheets`, `source_symbol_formats` (the older formats of the local symbol libraries), `target_symbol_format`, `converted_libraries`, `semantic_identity_preserved` (`true` only after the published bytes were read back and compared with the source as in steps 6 and 7) |
| `summary` | One concise human-readable line |

### Error fields

An error document contains `"ok": false` and `error` with `category`, `code`, `reason`, `message` and nonempty `recovery`. Error documents do not include project or toolchain fields.

| Exit | Category | Reasons in this slice |
| --- | --- | --- |
| `1` | `io_error` | `write_failed`, `copy_mismatch`, `publish_failed`, `cleanup_failed` (internal failure; `cleanup_failed` reports that the owned staging path could not be fully removed) |
| `2` | `invalid_input` | `usage`, `invalid_value`, `invalid_target`, `reference_not_unique`, `power_symbol`, `source_changed`, `invalid_destination`, `destination_exists`, `staging_exists`, `malformed_project`, `malformed_sheet`, `malformed_library`, `unreadable_project`, `unreadable_sheet`, `path_escape`, `limit_exceeded` |
| `4` | `unsupported_format` | `unsupported_format` (newer read-only format), `format_conversion_required` (older format in a no-rewrite mode) |
| `4` | `unsupported_scope` | `conversion_not_required`, `board_incompatible`, `not_toolchain_patch` |
| `5` | `external_tool_failure` | `conversion_failed`, `conversion_incomplete`, `conversion_mismatch` |
| `6` | `timeout` | `timeout` (the upgrade subprocess exceeded the timeout budget) |
| `7` | `environment` | Existing toolchain reasons plus `library_mismatch` and `unsupported_version` for recorded compatibility |

## Budgets

All budgets are fixed storage limits. Validation stays active in release builds. There is no recursion, variable-length array or critical-path dynamic allocation. The inspection budgets in [inspect-cli.md](inspect-cli.md#budgets-and-validation) also apply to the project, recorded profile and sheets loaded by `roundtrip`.

| Budget | Value |
| --- | --- |
| Project tree regular files | 256 |
| Project tree subdirectories | 16 (excluding the project root; 17 are refused) |
| Project tree directory depth | 8 levels |
| One copied file | 16 MiB, also for a board |
| Total project tree bytes | 64 MiB (includes the rendered `copperline-toolchain.json`, including replacement) |
| Path of a file that is read back from the copy | 1023 bytes, with the staging suffix `.copperline-stage` (17 bytes) in the directory name. A longer path is refused with `limit_exceeded` before the copy starts. This applies to the project file and each sheet. |
| Name of the destination directory | 110 bytes for the last component of `--copy`: a name has at most 127 bytes, and the staging suffix `.copperline-stage` uses 17. A name of 111 to 127 bytes is refused with `limit_exceeded` before the copy starts, also if the complete path is short. |
| Edited value | 511 bytes (512-byte text buffer including terminator) |
| Upgrade subprocess arguments | 4 including `argv[0]`, within the 8-argument adapter budget |

The staging path is `<destination>.copperline-stage`. An existing staging path, including a link or reparse point, is refused and never deleted. The destination parent is opened once as a pinned real-directory handle. The staging root is created exclusively relative to that handle with owner-only permissions, and its device/file identity is captured from the opened root handle; if identity capture fails, the command reports `cleanup_failed` and does not delete the path. All staged directory and file writes use handle-relative no-follow operations under the pinned staging root, so a path replacement cannot redirect writes to an unowned tree. A newly created staged file that fails regular-file validation is disposed through its handle on Windows and through a pinned parent-directory handle identity check on POSIX without deleting another path.

Cleanup of an owned staging tree is bounded to depth `CP_MAX_TREE_DEPTH + 2` and 4096 entry visits, uses pinned directory handles with no-follow identity checks, verifies the parent-relative root identity and never traverses or deletes links, reparse points, their targets or unowned replacement directories. A missing, renamed or replaced root returns `cleanup_failed`. After final removal, Copperline checks through the pinned parent that the staging name is absent; another entry at that name reports `cleanup_failed` and is preserved. The error names the directory that stays.

<a id="files-in-use-on-windows"></a>
**Files in use on Windows.** Another program, for example a virus scanner, can have a file open and so stop its removal or its rename. Copperline then tries again every 50 ms. The waits of one command, or of one MCP call, have a fixed limit for all files together:

| Step | Limit of all waits |
| --- | --- |
| Open a directory | about 1 second |
| Remove files and directories | about 2 seconds |
| Rename files and directories, also those of a [transaction](transactions.md) | about 3 seconds, and about 1 second for one rename |

So a file that stays open delays a command for at most about six seconds. If a private directory then stays, the error is `cleanup_failed`. If the command had an earlier error, that error stays, and its `recovery` also names the directory. If a later error replaces it, for example `saved_by_newer_kicad`, the `recovery` of the later error names the directory. A rename or the removal of a single file ends with the result of its command. A read-only file in a private directory also keeps the directory, without a wait. A stopped MCP call also removes its private directory. But its answer does not name a directory that stays: a call that passed the time limit gives a fixed `recovery`, a call that the end of the input stopped gives a fixed message, and a cancelled call has no answer. POSIX systems remove and rename an open file, so there is no wait.

Another program can replace an object during a wait. Copperline reads the identity of the object before the first try, and it compares the identity after each open. For the content of a private directory, the identity comes from the list of the directory. Copperline then removes or moves only the open object, and not what has its name. If the object was replaced, the step fails and the new object stays. A move or a rename never replaces an existing object. Two limits:

- If another program moves a file out of a private directory during the cleanup, the file stays at its new place, and the command does not report it.
- A FAT drive makes the identity from the place of the name in its directory. A new file can thus have the identity of the first one.

Publication requires the parent-relative staging identity to match the owned root. On Windows, publication renames the opened, verified staging root handle relative to the pinned destination parent with replace-if-exists disabled, so the moved tree is bound to the verified handle. On POSIX, Copperline rechecks the parent-relative staging identity immediately before an atomic no-replace rename (`renameat2` with `RENAME_NOREPLACE` on Linux or `renameatx_np` with `RENAME_EXCL` on macOS); other POSIX targets fail closed. The published destination is created only by that no-replace operation.

Supported guarantees and trust boundary: Copperline's handle-relative operations protect the staging tree from path redirection and protect other trees from writes or deletion by Copperline, and the owner-only staging permissions and protected Windows DACL isolate staged contents from other principals. The destination parent directory must not be writable by untrusted concurrent principals for the duration of the command. POSIX has no portable rename-by-directory-handle primitive, and an external `kicad-cli` process receives a pathname; a same-principal or privileged process that replaces the staging path during the final POSIX rename syscall or during tool execution is outside the supported guarantee. Copperline detects a replacement that is observable at its identity checks and reports `cleanup_failed` instead of publishing an unowned tree.

## Redistributable fixtures and verification target

`fixtures/roundtrip-mini/` is a three-sheet hierarchical KiCad 10 project with a nested child sheet under `nested/`, project-local symbol library `roundtrip-local.kicad_sym`, `sym-lib-table`, `.kicad_dru` rules and project settings. `fixtures/expected/roundtrip-mini-power-47k.kicad_sch` is the independent expected edit result for `R2` on `power.kicad_sch`. The original `inspect-mini` fixture is unchanged.

`fixtures/connectivity-mini/` is an original three-file, ten-sheet project. Its root has a T with a connection dot, a crossing with a dot, a T without a dot, a crossing without a dot and a T of three split wires. Labels are at the middle of wires. The root uses `channel.kicad_sch` three times. Each channel uses `nested/tap.kicad_sch` two times. All instances have their own references. A sheet field gives `R101`, `R201` and `R301` different values. `fixtures/expected/connectivity-mini.txt` is the hand-written list of all dots, nets, pins and values.

`fixtures/line-endings/` has one small project for each of LF, CRLF and mixed line endings, with and without a line end at the end of the files. `.gitattributes` prevents line-ending conversion of all fixtures and saved parser inputs.

The root `CMakeLists.txt` registers nine mandatory installed cases:

- `installed_roundtrip_synthetic`: no-op byte identity (unknown fields, order, numeric formatting, escaped and UTF-8 text, CRLF), single child `Value` edit with byte-exact unrelated files, same-value control, case-insensitive on-disk sheet identity, malformed/newer/oversized refusals without partial output, destination and staging-path safety, dangling destination links, edit source and destination close failures, POSIX backslash destination refusal, drive-root destination paths and budget boundaries for subdirectories, file count, depth, file size and total bytes. It uses the synthetic stub toolchain and runs on all hosts.
- `installed_roundtrip_upgrade_synthetic`: K2 patch/initial recording without rewrite, library and version refusal, project-local symbol/footprint/table format validation and refusal, K3 complete copy, conversion of older local symbol libraries with a changed pin, a missed conversion, a newer format and 16 or 17 libraries, local library/table preservation, mixed-format conversion, mixed-case board refusal, destination publish race, close failures during state restore, profile comparison and profile writes, unexpected tool files or non-sheet modifications/deletions, mixed-case PRL and recorded-profile identity cases, staging-root replacement writes/publish refusal with `cleanup_failed`, internal file/directory links and nonregular staged inventory refusal, missing/renamed staging root and creation identity failure, explicit `.kicad_pro`/`.kicad_sch` selection in a directory with another `.kicad_pro` entry, exact and one-byte-over 64 MiB output boundaries for a new or replaced rendered toolchain profile, conversion cleanup for extra tool files, timeouts, cleanup failure reporting and unowned link targets. It runs on all hosts. POSIX-only cases also cover internal file links and a staged FIFO. The POSIX and Windows fault unit cases cover pinned staging handles against symlink/junction replacement, no-replace handle publication, final root swap preservation and missing-root cleanup refusal.
- `installed_roundtrip_real_kicad`: runs only with a tested KiCad 10.0.9 build. It edits a child field, opens the copy, exports a netlist, force re-saves it with `kicad-cli sch upgrade --force`, reopens it and exports again, then checks identities and values with independent fixture expectations, netlist entries and `copperline inspect`. It also converts a three-sheet old-format copy with the pinned toolchain, verifies settings, rules, local library and table bytes, reopens it without rescue, exports a netlist with the local symbol resolved and re-saves it again. The original project stays byte-identical.
- `installed_roundtrip_shared_sheets`: inspects each instance of a shared and a nested shared sheet file, and checks the no-op copy and the connection dots. It edits a shared `Value` through the reference of the first, second and last instance, and requires the complete instance list, one changed file and no other changed byte. It refuses a reference that names different symbols in two instances. A lost dot must fail the check. It runs on all hosts without KiCad.
- `installed_roundtrip_line_endings`: checks the fixture line endings, no-op copies, and edits with a shorter, equal, longer, escaped and maximum-length value for each line-ending style. It compares hexadecimal text. It also makes a Git checkout with line-ending conversion on and requires unchanged fixture bytes; the same checkout without the repository rules must change them. It runs on all hosts and needs `git`.
- `installed_roundtrip_integrity`: uses the fault build of the command to change the source between planning and copying, and to damage the staged copy before the check, in all modes. Each case must fail without output. It also covers a lost or moved wire or dot in a conversion, references in several files, power symbols, instance data of two projects, a symbol without an entry for the sheet path, and edits in direct succession. On POSIX hosts it also checks the limits of the staging path and of the destination name, each with its own message and from two lengths of the test directory. It runs on all hosts without KiCad.
- `installed_roundtrip_connectivity_real_kicad`: runs only with a tested KiCad 10.0.9 build. It compares the dots and the KiCad netlist with the hand-written list after a no-op copy, a KiCad re-save, four edits and a re-save after each edit. Removing or moving one dot must fail, before and after a re-save. KiCad must also read an edited file with each line-ending style. It converts an old-format copy with the numbers in another form and compares the connections.
- `installed_unicode_texts`: makes a project with values, references, labels, sheet names and paths in several scripts, with quotation marks, escapes and hidden characters. It checks the reports of `inspect`, `roundtrip` and the MCP server, edits with such values, and refusals of invalid UTF-8, overlong forms and control characters. It runs on all hosts without KiCad.
- `installed_unicode_texts_real_kicad`: runs only with a tested KiCad 10.0.9 build. It compares the names of `inspect` with the netlist of KiCad, before and after an edit and a KiCad re-save.

### Check a save by the Schematic Editor window

The automatic tests re-save with `kicad-cli sch upgrade --force`. They do not open the Schematic Editor window. A save in that window runs extra clean-up code, for example for wires and connection dots, which these tests do not exercise. No automatic result here is evidence for a save in the window. A person can check it with these steps:

1. Make a copy outside the repository: `copperline roundtrip fixtures/connectivity-mini --copy <copy>`.
2. Open `<copy>/connectivity-mini.kicad_pro` in KiCad 10.0.9 and open the Schematic Editor. Do not move or change anything.
3. Open the sheets `Channel A` and `Channel A/Tap 1`, return to the root sheet and save with **File > Save**. If the save command is not available, KiCad found nothing to save. Record this result. Then change the title in **File > Page Settings** and save. Close KiCad.
4. From the repository root, run this command on one line. Use the full path of `kicad-cli`, and a netlist path outside `<copy>`:

```sh
cmake -DPROJECT=<copy>/connectivity-mini.kicad_sch -DEXPECTED=fixtures/expected/connectivity-mini.txt -DKICAD_CLI=<path-to-kicad-cli> -DNETLIST=<new-file.net> -P engine/tests/check_connectivity.cmake
```

`PASS connectivity: 92 matching lines` and exit 0 mean that all dots, nets, pins and values are the same. Otherwise the command exits nonzero and prints each `LOST` and `ADDED` line. A new dot on the T without a dot joins the nets `/BAR` and `/STEM`, and is a failure. Record the KiCad version, the operating system and the complete output.

The named cases are also added to the production evidence required case list and the hosted job lists. A local pass is not hosted evidence. Real KiCad conversion and re-save evidence must come from a tested hosted runner for the reviewed revision.

## Current limits

- Only the `kicad-10` profile and the schematic format `20260306` are supported. The tests use the tested `10.0.9` and `10.0.8` builds from the adapter profile.
- Conversion accepts source sheets whose syntax the current parser reads and whose format identifier is older than the profile identifier. An older format with incompatible syntax fails closed during validation or staging with no output.
- Project-local footprints, tables, rules and settings are copied byte-identical. Copperline refuses older footprints and tables. It converts older symbol libraries only with `--convert`.
- KiCad 10.0.8 ignores a complete library table if a description in it has an escaped quotation mark (`\"`). It then reports each local symbol as a missing library. Copperline does not change the table and does not report this. Remove such a quotation mark in the source project first.
- The test of the KiCad 9 formats uses the hand-written project `fixtures/kicad9-mini/`. KiCad 9 did not run in the tests.
- An edit cannot change one instance of a sheet file that is used more than once. KiCad stores one `Value` for all of them.
- The comparison after a conversion does not include the position of symbols, labels and sheet pins, so `semantic_identity_preserved` is not a complete proof of connectivity. For the complete comparison, use [`check upgrade`](schematic-check.md#upgrade-a-project) with the copy as `--target`.
- An edit cannot change a power net, or a part with units in several symbols.
- The command has no preview digest, lock check or recovery, because it never changes a project in place. [`copperline eval`](edits.md) has them. For a newer KiCad, use [`copperline upgrade`](upgrade.md).
- The command does not qualify candidate builds or publish toolchain updates. Those belong to issue #35.
