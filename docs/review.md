# Review a design and record decisions

`copperline review` shows what the evidence of a design proves, which decisions of a person are open, and if the exact revision is approved.

**Status.** This document is the contract for ticket #25. On 2026-12-23, the maintainer chose a signing key with a password as the method in [Authority](#authority).

## Terms

| Term | Meaning |
| --- | --- |
| Review file | `<name>.review.json`. It names the project, the requirements, the inputs, the results and the decisions. |
| Input | A file or a group of files with one SHA-256 digest |
| Row | One requirement, one operating case and one verification method |
| Manifest | The digest of all inputs, all evidence and the calculated state of each row |
| Item | One decision of a person. `schematic` is always the last item, and its digest is the digest of the manifest. |
| Record | One entry of the decision history: an approval, a rejection, a waiver or a reopening |

## Review file

All paths are relative to the directory of the review file and stay in it. Links that leave it are refused. An unknown or repeated member is an error.

```json
{
  "schema": "copperline.review.v1",
  "project": "amp",
  "requirements": "requirements.json",
  "inputs": [
    {"id": "part-u1", "kind": "part", "path": "parts/u1.json"},
    {"id": "model-u1", "kind": "model", "path": "models/u1.lib"},
    {"id": "bom", "kind": "bom", "path": "bom/bom.csv",
     "made_from": [{"id": "design", "sha256": "<64 digits>"},
                   {"id": "toolchain", "sha256": "<64 digits>"}]}
  ],
  "results": [
    {"requirement": "REQ-1", "case": "nominal", "method": "ngspice:dc-load",
     "measured": {"value": "5.01", "unit": "V"},
     "tool": "ngspice 42", "requirement_sha256": "<64 digits>",
     "evidence": {"path": "evidence/dc-load.json", "sha256": "<64 digits>"},
     "inputs": [{"id": "design", "sha256": "<64 digits>"},
                {"id": "toolchain", "sha256": "<64 digits>"},
                {"id": "model-u1", "sha256": "<64 digits>"}]}
  ],
  "items": [
    {"id": "part-u1", "title": "Use this regulator", "risk": "No second source",
     "inputs": ["part-u1"], "after": []}
  ]
}
```

- `kind` is `part`, `profile`, `model`, `library`, `file`, `evidence`, `bom`, `drawings`, `assumptions`, `simulation`, `constraints`, `test_points`, `bench_procedure`, `schematic_check` or `check`. [The package of a design](package.md) needs some of them.
- `path` is a file or a directory. The digest of a directory has the hash and the name of each file in it, as for `design`. An empty directory is refused.
- `made_from` states the inputs from which a file was made, with their hashes at that time. It can name `requirements`, `design`, `toolchain` and earlier inputs. A `bom`, `drawings`, `test_points` and `schematic_check` need it, with `design` and `toolchain`. Each other input can have it. If a hash is different now, the input is old, and it blocks the approval.
- A `schematic_check` is the JSON report of `copperline check schematic`, a `constraints` is the one of `copperline generate constraints`, and a `check` is the one of each other `copperline check`. Its `ok` and `complete` must be `true`. If they are not, or if the file is not such a report, the input blocks the approval (`"problem": "check_not_passed"`). Reports of the board checks `copperline check obligations` and `copperline check board` are not accepted yet: such an input always has this problem. A `drawings` is the directory of `copperline generate review`, and it has the same problem if its `drawings.json` does not state `complete` with the result `no_errors`. Copperline also reads each `.json` file of `design`, of the drawings and of each other input, at each place in a directory. It does not read a report in a file with another name. The input has this problem if such a file is a report of `copperline simulate` without `ok` or `complete`, or if it is not valid JSON in UTF-8 without a byte order mark. So a variation study must pass, and a study that stopped early blocks.
- Three inputs always exist. `requirements` is the requirements file. `design` is each project file except those in [Files that `design` does not have](#files-that-design-does-not-have). `toolchain` is the KiCad version, the commit and the fingerprints of both libraries in `copperline-toolchain.json`. Thus a KiCad patch changes `toolchain` and not `design`.
- A result has `measured`, or `outcome` (`pass`, `fail`, `not_applicable`) with `reason`. Copperline calculates PASS and FAIL of a measured value from the limits of the requirement. An `outcome` is a claim of the author of the file, and the report shows it as `"claimed": true`.
- `requirement_sha256` is the digest of the subject, the measurement, and the conditions of this case at the time of the evidence. The report shows the current one for each row. If the conditions change, the result gives `stale_requirement`. A changed limit does not need new evidence, because Copperline compares the value again. A claim has no value to compare, so an `outcome` needs `claim_sha256` of the report in this member. It also covers the limits. Thus an `outcome` gives `stale_requirement` after a changed limit, and a person must state it again.
- The hashes in `inputs` of a result are those at the time of the evidence. The report shows the current hash of each input that a result names.
- A result with the input `design` also needs the input `toolchain`, because KiCad reads the design. The same applies to a result with `KiCad` in the name of its `tool`, in capital or small letters. If `toolchain` is not there, the review file is refused (`invalid_review`), and the message says what to add. Thus a KiCad patch makes each such result stale, and a result of a datasheet stays.
- `after` names earlier items only.
- `project` is a directory next to the review file, not a link, with a KiCad project file. `copperline tx --recover` finds the review there.
- The names `requirements`, `design`, `toolchain`, `schematic` and `all` are reserved. The name of an input or item has letters, digits, `.`, `_` and `-` only.
- A number is a text, for example `"5.01"`, with 6 digits or less after the point. A measured result needs `tool`.
- Each result and each item needs 1 to 16 inputs. Without an input, a change cannot make it obsolete.
- `title` and `risk` cannot be empty. A result that no requirement, case and method has is an error (`unknown_result`).
- The file of an input must exist (`missing_input`). The limits are 125 inputs, 768 results, 63 items, 256 KiB for the review file, 128 MiB for a board and 16 MiB for each other file.

### Files that `design` does not have

| File | Why this is safe |
| --- | --- |
| `copperline-toolchain.json` | The input `toolchain` covers it. |
| `copperline-upgrade.json` | It names the origin of an upgraded copy. KiCad does not read it. |
| `*.kicad_prl` | The local state of the window, for example the visible layers. It has no design data. |
| `~*.lck` | It shows that an editor is open. |
| `fp-info-cache` | A list of footprints that KiCad makes again. |
| `<name>-backups/*.zip` | Backups. KiCad does not read them as a part of the design. Each other file in this directory is in `design`. |
| `.history`, `.git` | Earlier revisions, in the first level of the project directory only. |

A sheet could have such a name or place, or be in another directory. Its change would not change `design`. Therefore Copperline reads each sheet of the hierarchy, and refuses the review when `design` cannot cover one of them. The message says that the review cannot be approved.

| `reason` | Condition |
| --- | --- |
| `path_escape` | A sheet is not in the project directory, for example `../psu.kicad_sch`. |
| `unsupported_sheet_name` | A sheet is one of the files in the table above. |
| `unsupported_top_level_sheet` | `schematic.top_level_sheets` of the project file names a sheet that is not `<project>.kicad_sch`. Copperline does not read these sheets. |
| A reason of [`copperline inspect`](inspect-cli.md) | Copperline cannot read the project file or a sheet. |

A sheet in a normal directory of the project, for example `sub/psu.kicad_sch`, is in `design`.
A library, a 3D model or a drawing sheet that is not in the project directory is not in `design`. If a decision depends on such a file, copy it to the directory of the review file and make it an input. The fingerprints in `toolchain` cover the installed libraries of KiCad.

## Rows

There is one row for each requirement, case and method.

| State | Condition |
| --- | --- |
| `pass`, `fail` | A current result, calculated or claimed |
| `not_checked` | `missing_result`, `stale_requirement`, `stale_input` (with the names of the inputs), `evidence_missing`, `evidence_changed`, `duplicate_result`, or a reason of the requirements check |
| `not_applicable` | A claim with a reason |
| `waived` | A valid waiver. The original state, values and reason stay in the row. |

The first reason that applies is in the report:

1. An open question of the requirement, for example `ambiguous_load_mode`, or `incompatible_unit`. This applies also to an `outcome`.
2. `duplicate_result`: two results for one row prove nothing. `missing_result`: there is none.
3. `evidence_missing`: the result has no `evidence`, or the file does not exist. Only `not_applicable` can be without evidence. `evidence_changed`: the file has another hash.
4. `toolchain_not_recorded`: the result used `toolchain`, but the project has no `copperline-toolchain.json`.
5. `stale_requirement`: the evidence is for other conditions.
6. `stale_input`.

A failure is `not_checked` when its evidence is not current. The measured value stays in the report.
Requirements that are not valid give an error and no rows. Without a mandatory requirement for the schematic stage, nothing is checked, and the revision is a draft.

An input with an old `made_from`, or a check that did not pass, blocks the approval too. A waiver is for a row, so it does not accept such an input: correct the design and make the file again.

A row of a mandatory requirement with a method for the schematic stage blocks the approval while it is `fail` or `not_checked`. Rows for a later stage are in the report with `"due": "production"` and do not block.

## Digests

SHA-256 with one line for each value (`cp_sha256_line`).

- **Row:** `row`, key, requirement digest, original state, reason, `reason` of the outcome, measured value, `tool`, the recorded `requirement_sha256`, the path of the evidence, its recorded hash and its current hash. Then for each input of the result its name, its recorded hash and its current hash. Thus a change of what a result states also makes its approvals and waivers obsolete.
- **Requirement digest:** subject, measurement, minimum, maximum, and for each condition of the case its name, minimum, maximum and load mode. Thus a waiver for old limits or conditions does not accept a result for new ones.
- **`requirement_sha256`:** the same lines without the minimum and the maximum of the requirement.
- **Item:** `item`, name, title, risk, `inputs`, each input with its current hash, `rows`, the digest of each row that depends on one of these inputs, `after`, and the digest of each item in `after`.
- **Manifest:** `copperline.review.v1`, the hash of the review file, `inputs`, each input with its hash, `evidence`, each evidence path with its current hash, `rows`, and each row digest.
- **`design`:** the hash and the name of each file, sorted by name. **`toolchain`:** `toolchain`, version, commit, and the fingerprints of the symbols and footprints. Without a record it is one line, `toolchain absent`.

A value that does not exist is an empty line. A quantity has the form `4.75 V`. A row digest does not depend on a waiver.
A changed input changes only the digests that use it. The item `schematic` always changes.

## Items

| State | Condition |
| --- | --- |
| `pending` | No decision for this item, a reopening is the last record, or an approved item is after an item that is not approved |
| `approved` | The last valid record approves this exact digest, and each item in `after` is approved |
| `rejected` | The last valid record rejects this exact digest |
| `superseded` | The last valid record is for another digest |

The item `schematic` is after each other item.

`authority` is `approved` only if each item is approved, no row and no input blocks, and the history is complete. In each other case it is `draft`. No option and no member of a file can set it.

## Command

`copperline review <name.review.json> [--require approved]` writes one JSON report (`copperline.review-report.v1`). It changes no file and does not need KiCad.

| Exit | Meaning |
| --- | --- |
| 0 | The report is complete, also for a draft |
| 2 | An input is not valid |
| 3 | With `--require approved`: the revision is a draft (`not_approved`). Always: an interrupted change of the project is open (`transaction_pending`) |
| 1, 7 | An internal error, or an error of the environment |

- `complete` is false when there is no manifest. Then there are no items and rows, and `error` has the reason.
- `inputs` has each input with its kind, its current hash and `made_from` with the recorded and the current hash of each source. `problem` is `made_from_changed` or `check_not_passed` for an input that blocks.
- `blocking` has each item, each row and each input that prevents the approval. `later` has the checks for the production stage.
- An item has its `decision`. `person` and `key` are there only with a proof. `claimed_reviewer` is the name in the record.
- `changed_inputs` of a `superseded` item has each input with another hash than a result recorded. A record has no hashes of inputs, so this is `null` when no result shows the change.
- A `waiver` that does not apply has `"valid": false` and a `problem`: `result_changed`, `date_not_permitted`, `waiver_expired` or `not_necessary`.
- `refused` has each approval and waiver without a proof.
- `next` is a command that helps now, or `null`.

### Commands for a decision

| Command, after `copperline review <file>` | Necessary | Optional |
| --- | --- | --- |
| `--approve all\|<item>...` | `--manifest`, `--person` | `--reason` |
| `--waive <row>` | `--manifest`, `--person`, `--reason`, `--risk`, `--expires <date>\|revision` | |
| `--reject <item>...` | `--person`, `--reason` | `--manifest` |
| `--reopen <item-or-row>...` | `--person`, `--reason` | `--manifest` |
| `--sign <number>` | `--key` | |

The first four read the review again, check the rules and add exactly one record. They never write to the project or to the review file. The report (`copperline.review-record.v1`) has the number, the file and the targets with their digests, and `next`.

- `--manifest` is the digest in the report that the person saw. If a file changed after that, the command stops with exit 4 (`stale_manifest`).
- `all` is each item. It never includes a waiver.
- An approval and a waiver have no effect until the person signs them: `has_effect` is false and `signature` is `missing`.
- `--sign` checks the record again with the same rules. It writes the text for the person to the terminal itself (`/dev/tty`, or `CONOUT$` on Windows), also if standard error goes to a file: the manifest, each target with its risk, each result that is not a calculated pass, and what changed after the last signed decision. Control characters and characters that change the direction of a text are visible as `\u` escapes.
- `--sign` stops with `display_failed` before the question for the password if the terminal does not take the complete text, or if there is no terminal. Then nothing is signed.
- After the signature, `--sign` reads the review again. If this fails, the signature stays. The message then starts with the number of the record, for example "Record 3 has a signature now", and `record` in the report has `"signature": "not_checked"`. The decision has effect when the files are as they were. To prevent this, delete `<number>.json.sig`.
- The MCP server has no tool that adds a decision.

| Exit | `reason` |
| --- | --- |
| 1 | `write_failed`: the history is as it was, and there is no new signature. `not_confirmed`: the record is in the history, but the storage did not confirm it. `signature_not_removed`: Copperline did not confirm the new signature and cannot remove it, so delete `<number>.json.sig`. `internal` |
| 2 | `usage`, `unknown_target`, `name_not_permitted` (`--approve`, `--waive`), `cannot_waive`, `date_not_permitted`, `invalid_expiry`, `waiver_expired`, `nothing_to_reopen`, `invalid_decision`, `other_review`, `unknown_record`, `signature_not_necessary`, `already_signed`, `limit_exceeded`. For the signature: `record_unreadable`, `signature_exists`, `key_unreadable`. Also each reason for a review that cannot be read, for example `missing_input`. |
| 3 | `approval_blocked`: a result or an old input blocks `schematic`, nothing was checked, or another item is not approved in this record or before. `history_damaged`, `transaction_pending`. For the signature: `key_without_password`, `name_not_permitted`, `signature_refused` |
| 4 | `stale_manifest`, `target_changed`, `history_changed`, `record_changed`: the record changed while the person read it |
| 5 | `signing_failed`: `ssh-keygen` made no signature, for example after a wrong password. `verifier_failed`: it did not confirm the signature, and Copperline removed it. `signature_invalid`: see below. |
| 6 | `signing_timeout`: the password did not arrive in 5 minutes. |
| 7 | `display_failed`, `no_terminal`, `no_approvers`, `approvers_not_protected`, `verifier_missing` |

- With an exit of 2, 3 or 4, no record was added.
- `record_changed` and `signature_refused` can come after the signature. The message then says that the record has a signature now.
- `signature_invalid` after `--sign`: the new signature is not for the record that the person read. Copperline removes the file. But a signature of other content can exist, and another program can have a copy. Do not use the key again. The administrator must remove it from the list of approvers. Then make a new key.

## History

The records are in `<name>.decisions/`, next to the review file: `0001.json`, `0002.json` and so on. Copperline only adds records. Each record has the SHA-256 of the record before it. A missing, changed or repeated record gives `history_damaged`, and then nothing is approved. The hashes cannot show that somebody removed the newest records.

```json
{"schema": "copperline.decision.v1", "sequence": 2, "previous": "<64 digits>",
 "review": "amp.review.json", "action": "waive", "stage": "schematic",
 "manifest": "<64 digits>",
 "targets": [{"id": "REQ-1/nominal/ngspice:dc-load", "digest": "<64 digits>"}],
 "original": {"state": "fail", "reason": "above_max", "expected": "4.75..5.25 V", "measured": "5.31 V"},
 "reviewer": "r.example", "date": "2026-12-23",
 "reason": "...", "risk": "...", "expires": "2027-06-30"}
```

| Action | Targets | Needs a person |
| --- | --- | --- |
| `approve` | One or more items. `schematic` is not possible while a row blocks it. | yes |
| `waive` | Exactly one row that is `fail` or `not_checked`. Needs `reason`, `risk` and `expires`: a date, or `revision` for this manifest only. | yes |
| `reject` | One or more items, with `reason` | no, because it removes authority only |
| `reopen` | One or more items or waivers, with `reason` | no |

- A waiver is for a row only. Therefore a damaged history, a refused path, an open transaction or a missing proof of a person cannot be waived.
- An approval without a valid proof stays in the history, and the report lists it in `refused`. It never changes the state of an item.
- A waiver with a date stays when other files change. Therefore the row digest must cover all that the waiver is about. A date is not permitted (`date_not_permitted`), and `expires` must be `revision`, in these cases:
  - The row has no result, for example with `missing_result`. There is no input that a change can make stale.
  - The row has two or more results (`duplicate_result`). The row digest does not show the values of the other results.
  - The evidence is for other conditions (`stale_requirement`).

  This applies also when the row has another `reason` that comes first, for example `ambiguous_load_mode`. The rule applies when the command makes the record and when the review uses it.
- A reopening does not change project files.
- An approval is for exact bytes. If a file changes and then gets its old bytes back, the old approval is valid again. After a reopening it is not, and the item needs a new approval.
- An interrupted command can leave `0003.new-0`. The history ignores it, and the next record removes it.
- Git can change the line ends of a record on Windows, and the history is then damaged. Put `*.decisions/** -text` in `.gitattributes`.
- `copperline tx --recover` and the undo of a checkpoint first add a reopening of each item and waiver of each `*.review.json` next to the project that names it. Thus the old files do not get their old approval back.
- If a review with decisions cannot be reopened, the undo of a finished change does not start. This includes a damaged history, and a review file that is damaged or cannot be read, because a repair could bring the old approval back. The recovery of an interrupted change continues, because the project needs a way back. See [Reviews](transactions.md#reviews) for the reasons and the next step.

## Affected decisions

The previews of [`copperline upgrade`](upgrade.md) and [`copperline eval`](edits.md) list what the change does to each review next to the project, before a person confirms it. Copperline calculates each review two times: with the files of now, and with the staged project. The digests above then show what applies. Thus only `design` and `toolchain` can be different. `affected_approvals` has one object for each review:

| Member | Meaning |
| --- | --- |
| `kind` | `review` |
| `result` | `decisions_obsolete`, `no_decision_obsolete`, or `not_known` |
| `review` | The name of the file next to the project, or `null` when the directory cannot be searched or has too many reviews |
| `problem` | Why the decisions are not known, for example `invalid_review`, `unreadable_review`, `invalid_path` or `history_damaged`, or `null`. A review of a project that does not exist is `invalid_review` here. A person must then examine the review. |
| `changed_inputs` | `design`, `toolchain`, both or none |
| `decisions` | Each item and waiver with a decision: `id`, `effect`, `action`, `record` (its number) and `proved` |
| `results` | Each result: `id` and `effect` |
| `omitted` | The entries that have no place in the report. All reviews together can have 2048. `result` and the numbers in `summary` also count these entries. |

| `effect` | It applies now | It applies after the change |
| --- | --- | --- |
| `obsolete` | yes | no |
| `unchanged` | yes | yes |
| `not_current` | no | no |
| `current_again` | no | yes, for example because the change puts the approved files back |

- `effect` compares the digest and the end of a waiver only. A record with `"proved": false` has no authority, also when it is `unchanged`.
- An item with a reopening as its last record has no decision, so it is not in the list.
- `summary` has the number of the decisions that become obsolete, of those that apply again, and of the reviews that a person must examine. It does not name a kind without an entry.
- The list transfers no decision and changes no file.

## Authority

An SSH signature proves an approval or a waiver. The private key has a password that only the person knows. An agent can prepare the record, but it cannot sign it.

The method is in `authority_ssh.c`, behind `CpAuthoritySource` of `decision.h`. Another method can replace it without a change of the history.

1. The person makes one key: `ssh-keygen -t ed25519 -f <key>`, with a password.
2. An administrator puts the public key in the list of approvers. This is necessary one time for each computer that checks approvals.
3. An agent or the person prepares a record: `copperline review <file> --approve all --manifest <digest> --person <name>`. It has no effect yet.
4. The person runs `copperline review <file> --sign <number> --key <key>` in a terminal. It shows the manifest, the items, the waiver and the risks, and then `ssh-keygen` asks for the password. The signature is in `<number>.json.sig`.

The list has one line for each key of a person:

```text
r.example namespaces="copperline-decision" ssh-ed25519 AAAA...
```

### Set up one computer

Do this one time for each computer that checks approvals. `<name>` is the name for `--person`, for example `r.example`.

Linux and macOS (`/etc` is a link on macOS, and Copperline reads the real path):

```sh
ssh-keygen -t ed25519 -f ~/copperline-key
sudo install -d -m 755 /etc/copperline
echo "<name> namespaces=\"copperline-decision\" $(cat ~/copperline-key.pub)" | sudo tee -a /etc/copperline/approvers
sudo chmod 644 /etc/copperline/approvers
```

Windows: make the key in a normal PowerShell. Then open PowerShell as an administrator for the last two commands.

```powershell
ssh-keygen -t ed25519 -f $HOME\copperline-key
New-Item -ItemType Directory -Force "$env:ProgramFiles\copperline"
Add-Content -Encoding ascii "$env:ProgramFiles\copperline\approvers" ('<name> namespaces="copperline-decision" ' + (Get-Content "$HOME\copperline-key.pub"))
```

Run Copperline itself as a normal user. Keep a copy of the key file and its password: without them, you need a new key and new approvals.

### Rules

| Rule | Reason |
| --- | --- |
| The list is `/etc/copperline/approvers` (macOS: `/private/etc/copperline/approvers`), or `copperline\approvers` in the Program Files directory of Windows. The registry of the computer gives this directory. No option, variable or project file can name another list. | An agent with the rights of the person cannot add its own key. |
| A list that the current user can change is refused (`approvers_not_protected`). On POSIX, root owns the file and each directory above it, no group and no other user can write to them, and no part of the path is a link. On Windows, the user has no right to write, delete or change the permissions of the file and its directory, and cannot replace a directory above it. | The same |
| The check does not accept a list when it runs as root, or as an administrator with full rights. | Root can change each file, so the list proves nothing there. Run Copperline as a standard user, also in a container. |
| The format is that of `allowed_signers` of OpenSSH. The namespace is `copperline-decision`. | A signature for another purpose, for example a Git commit, is not an approval. |
| The program is `/usr/bin/ssh-keygen`, or `OpenSSH\ssh-keygen.exe` in the system directory of Windows. `PATH` has no effect. OpenSSH 8.2 or later is necessary. | An agent cannot put another program in its place. |
| The name in the signature must be the `reviewer` of the record. A name has no white space, does not start with `-`, and has none of these characters: `*`, `?`, `!`, `,`, `#`, `\`, `'` and `"`. On Windows, it has ASCII characters only. | The record cannot name another person, and the list cannot read the name as a pattern. |
| `ssh-keygen` gets the exact bytes that Copperline parsed, not the path of the record. On Linux, they are in a file in memory with seals, so no program can change them. On other POSIX systems, they come through a pipe, which has no name. On Windows, they are in a temporary file that no other program can open. | `ssh-keygen` asks for the password first and reads the bytes after that. A change of the record or of these bytes in this time has no effect. |
| `--sign` signs only the record that it showed (`record_changed`), and never changes an existing signature. The text goes to the terminal in which `ssh-keygen` asks for the password (`display_failed`). | The person signs what is on the screen. |
| `--sign` refuses a key without a password (`key_without_password`). It does not use `ssh-agent` or a program that gives the password, and it needs a terminal (`no_terminal`). | An agent could use them. |

A record without a proof has one of these reasons:

| Reason | Condition |
| --- | --- |
| `no_proof` | There is no signature. |
| `signature_invalid` | The file is not a signature of these bytes for `copperline-decision`. |
| `name_not_permitted` | The signature is good, but the list does not permit this key for this name now. Or the name has a character that is not permitted. |
| `no_approvers` | The list is missing, or the user cannot read it. |
| `approvers_not_protected` | See the rules above. |
| `verifier_missing`, `verifier_failed` | There is no `ssh-keygen`, or it gave no clear answer in 10 seconds. |

The list applies at the time of the check. After an administrator removes a key, or after the date in `valid-before`, the earlier approvals with this key have no effect.

**Limits.**

- Do not add the key to `ssh-agent`, and do not give the password to an agent: each program of the person can then sign.
- A signature does not show if its key has a password. A person can sign with `ssh-keygen` directly, and then Copperline cannot refuse a key without a password. The administrator must ask for this before the key goes into the list.
- An agent with administrator rights can change the list or Copperline itself. This includes `sudo` without a password.
- On Linux, the system must permit a file in memory with seals (`memfd_create`). If it does not, there is no signature (`signing_failed`) and no proof (`verifier_failed`).
- An agent that runs as the same user can change how Copperline starts, for example with a debugger, `LD_PRELOAD` or a container, or record the password while the person types. Check the approval on another computer if this is a risk.
- The signature shows that somebody knew the password. It does not show that the person read the design.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_review` | Each state and reason, the limits, each kind of changed input, waivers, refused forms, reopening, each refusal of a decision, the signature with a source and a signer of the test, and a bounded random dependency graph with its own oracle. The list of affected decisions before a random change is equal to the state after it. An undo does not give a proved approval back, also when a history cannot take a record. A sheet outside `design` never gives an approval. For each reason, a waiver with a date ends when its result changes |
| `installed_review` | The installed command without KiCad. The script calculates each digest again from this document. A command without a decision leaves all files as they were, and a decision adds one record only |
| `unit_decision`, `unit_decision_faults` | The form of a record, the rules for its action, a damaged history, and each interruption while a record is added |
| `unit_authority` | The product uses only the list and the `ssh-keygen` of the system. The rights of the list on this computer |
| `unit_authority_faults` | The method with the real `ssh-keygen` and a list of the test: each reason, each answer of the program that is not exact, and the rights of the list with a restricted token on Windows. On POSIX also a session in a terminal: the text before the password, a signature, a time limit, an interruption. On Linux another program that tries to change the bytes while the child waits. Each reason of `--sign` and of the commands is in the table of the exits |
| `unit_mcp` | No tool and no parameter of the MCP server can add a decision |
| `fuzz_replay` | The readers of the review file (`review-json`) and of a record (`decision-json`) |
