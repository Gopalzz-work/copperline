# Review a design and record decisions

`copperline review` shows what the evidence of a design proves, which decisions of a person are open, and if the exact revision is approved.

**Status.** This document is the contract for ticket #25. The user did not confirm the method in [Authority](#authority) yet.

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
    {"id": "model-u1", "kind": "model", "path": "models/u1.lib"}
  ],
  "results": [
    {"requirement": "REQ-1", "case": "nominal", "method": "ngspice:dc-load",
     "measured": {"value": "5.01", "unit": "V"},
     "tool": "ngspice 42",
     "evidence": {"path": "evidence/dc-load.json", "sha256": "<64 digits>"},
     "inputs": [{"id": "design", "sha256": "<64 digits>"},
                {"id": "model-u1", "sha256": "<64 digits>"}]}
  ],
  "items": [
    {"id": "part-u1", "title": "Use this regulator", "risk": "No second source",
     "inputs": ["part-u1"], "after": []}
  ]
}
```

- `kind` is `part`, `profile`, `model`, `library`, `file` or `evidence`.
- Three inputs always exist. `requirements` is the requirements file. `design` is each project file except `copperline-toolchain.json` and `copperline-upgrade.json`. `toolchain` is the KiCad version, the commit and the fingerprints of both libraries in `copperline-toolchain.json`. Thus a KiCad patch changes `toolchain` and not `design`.
- A result has `measured`, or `outcome` (`pass`, `fail`, `not_applicable`) with `reason`. Copperline calculates PASS and FAIL of a measured value from the limits of the requirement. An `outcome` is a claim of the author of the file, and the report shows it as `"claimed": true`.
- The hashes in `inputs` of a result are those at the time of the evidence.
- `after` names earlier items only.

## Rows

There is one row for each requirement, case and method.

| State | Condition |
| --- | --- |
| `pass`, `fail` | A current result, calculated or claimed |
| `not_checked` | `missing_result`, `stale_input` (with the names of the inputs), `evidence_missing`, `evidence_changed`, `duplicate_result`, or a reason of the requirements check |
| `not_applicable` | A claim with a reason |
| `waived` | A valid waiver. The original state, values and reason stay in the row. |

A row of a mandatory requirement with a method for the schematic stage blocks the approval while it is `fail` or `not_checked`. Rows for a later stage are in the report with `"due": "production"` and do not block.

## Digests

SHA-256 with one line for each value (`cp_sha256_line`).

- **Row:** key, original state, reason, measured value, evidence hash, and the name and current hash of each input of the result.
- **Item:** name, title, risk, each input with its current hash, each row that depends on one of these inputs, and the digest of each item in `after`.
- **Manifest:** the hash of the review file, each input, each evidence file and each row digest.

A changed input changes only the digests that use it. The item `schematic` always changes.

## Items

| State | Condition |
| --- | --- |
| `pending` | No decision for this item, or a reopening is the last record |
| `approved` | The last valid record approves this exact digest, and each item in `after` is approved |
| `rejected` | The last valid record rejects this exact digest |
| `superseded` | The last valid record is for another digest |

`authority` is `approved` only if each item is approved, no row blocks, and the history is complete. In each other case it is `draft`. No option and no member of a file can set it.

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
| `approve` | One or more items. Not possible while a row blocks `schematic`. | yes |
| `waive` | Exactly one row that is `fail` or `not_checked`. Needs `reason`, `risk` and `expires`: a date, or `revision` for this manifest only. | yes |
| `reject` | One or more items, with `reason` | no, because it removes authority only |
| `reopen` | One or more items or waivers, with `reason` | no |

- A waiver is for a row only. Therefore a damaged history, a refused path, an open transaction or a missing proof of a person cannot be waived.
- An approval without a valid proof stays in the history, and the report lists it in `refused`. It never changes the state of an item.
- A reopening does not change project files.
- An interrupted command can leave `0003.new-0`. The history ignores it, and the next record removes it.
- Git can change the line ends of a record on Windows, and the history is then damaged. Put `*.decisions/** -text` in `.gitattributes`.
- `copperline tx --recover` first adds a reopening of each item and waiver of each `*.review.json` next to the project that names it. Thus the old files do not get their old approval back.

## Authority

An SSH signature proves an approval or a waiver. The private key has a password that only the person knows. An agent can prepare the record, but it cannot sign it.

The method is in `authority_ssh.c`, behind `CpAuthoritySource` of `decision.h`. Another method can replace it without a change of the history.

1. The person makes one key: `ssh-keygen -t ed25519 -f <key>`, with a password.
2. An administrator puts the public key in the list of approvers. This is necessary one time for each computer that checks approvals.
3. An agent or the person prepares a record: `copperline review <file> --approve all --person <name>`. It has no effect yet.
4. The person runs `copperline review <file> --sign <number> --key <key>` in a terminal. It shows the manifest, the items, the waiver and the risks, and then `ssh-keygen` asks for the password. The signature is in `<number>.json.sig`.

The list has one line for each key of a person:

```text
r.example namespaces="copperline-decision" ssh-ed25519 AAAA...
```

| Rule | Reason |
| --- | --- |
| The list is `/etc/copperline/approvers` (macOS: `/private/etc/copperline/approvers`), or `copperline\approvers` in the Program Files directory of Windows. The registry of the computer gives this directory. No option, variable or project file can name another list. | An agent with the rights of the person cannot add its own key. |
| A list that the current user can change is refused (`approvers_not_protected`). On POSIX, root owns the file and each directory above it, no group and no other user can write to them, and no part of the path is a link. On Windows, the user has no right to write, delete or change the permissions of the file and its directory, and cannot replace a directory above it. | The same |
| The check does not accept a list when it runs as root, or as an administrator with full rights. | Root can change each file, so the list proves nothing there. Run Copperline as a standard user, also in a container. |
| The format is that of `allowed_signers` of OpenSSH. The namespace is `copperline-decision`. | A signature for another purpose, for example a Git commit, is not an approval. |
| The program is `/usr/bin/ssh-keygen`, or `OpenSSH\ssh-keygen.exe` in the system directory of Windows. `PATH` has no effect. OpenSSH 8.2 or later is necessary. | An agent cannot put another program in its place. |
| The name in the signature must be the `reviewer` of the record. A name has no white space, does not start with `-`, and has none of these characters: `*`, `?`, `!`, `,`, `#`, `\`, `'` and `"`. On Windows, it has ASCII characters only. | The record cannot name another person, and the list cannot read the name as a pattern. |
| `ssh-keygen` gets the exact bytes that Copperline parsed, not the path of the record. | A change of the file at the same time has no effect. |
| `--sign` signs only the record that it showed (`record_changed`), and never changes an existing signature. | The person signs what is on the screen. |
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
- An agent that runs as the same user can change how Copperline starts, for example with a debugger, `LD_PRELOAD` or a container, or record the password while the person types. Check the approval on another computer if this is a risk.
- The signature shows that somebody knew the password. It does not show that the person read the design.
