# Transactions, recovery and undo

A command that changes several files of a project uses one transaction. The change is complete, or `copperline tx` can put the old files back. The transaction code is in `engine/src/project_tx.c` and `engine/src/tx_*.c`.

## Commands

```text
copperline tx <project>
copperline tx <project> --recover <digest>
copperline tx <project> --checkpoint <name>
copperline tx <project> --checkpoint <name> --recover <digest>
```

1. The first form shows the open transaction and all checkpoints. It changes nothing. For each file, it shows its place and what a recovery does with it.
2. `next` in the report is the exact next command. It contains the digest of the state that the report shows. If the state changes, the digest is refused (`stale_digest`, exit code 4).
3. `--checkpoint` shows the undo of a finished change.
4. The report does not take the lock. It reads the list of the checkpoints, the open transaction, its state and the place of each file, and then all of this again. If one of them changed, it starts again, at most 8 times. Thus the report is the state of one moment between the changes of other Copperline commands. A transaction is in the list or open, never both, and a file that Copperline moves at that time is not `unknown`. After 8 times, for example while a large change moves its files, the report gives `transaction_busy` (exit code 3). For the changes of other programs, the report shows what the two reads found.

`<project>` is the project directory, its `.kicad_pro` file or its root `.kicad_sch` file. The command also finds a project when the interruption took the named file.

The report has the schema `copperline.tx.v1` and the members `ok`, `summary`, `next`, `project`, `approvals_restored`, `approvals_reopened`, `approvals_not_reopened`, `transaction`, `checkpoints` and `error`. `checkpoints` is `null` when the list could not be read. After a complete recovery, this is not an error: `ok` stays `true`, and `summary` says that the recovery is complete. The exit code is 3 when a file needs a review, when an open transaction stops the command, when another command changes the project (`transaction_busy`), or when an undo does not start because of [a review](#reviews).

A recovery does not restore an approval. `approvals_restored` is always `false`. Review and confirm the project again.

### Reviews

The old files have the digests of their old approval. Therefore, before the first file moves, a recovery or an undo adds a [reopening](review.md#history) to each `*.review.json` next to the project that names it and has decisions. The record names the checkpoint or the interrupted transaction.

| Member | Content |
| --- | --- |
| `approvals_reopened` | Each review with decisions that are now open: `file`, `reason` (the text of the record) and `new_records` |
| `approvals_not_reopened` | Each review that Copperline cannot reopen: `file` and `reason`, for example `invalid_review`, `unreadable_review`, `history_damaged` or `write_failed`. `file` is `null` when the directory cannot be searched (`unreadable_directory`) or has more than 16 reviews (`limit_exceeded`). |

The recovery of an **interrupted** change always continues, because the project needs a way back. The exit code stays the same. `summary` says that an old approval can apply again and that a person must examine the reviews. It says this also after `recovery_required`.

The undo of a **finished** change does not start if a review with decisions cannot be reopened, because its old approval could then apply again. A repair of the review or of its history could also bring the approval back, with no trace of the undo. The exit code is 3, the reason is `approval_not_reopened`, and no file of the project moves. `summary` has the cause and the name of the review, and `error.recovery` has the next step:

| Cause | Next step |
| --- | --- |
| `history_damaged` | Repair the `.decisions` directory: put missing or changed records back, and move each other file out of it. `copperline review` names the first file with a problem. |
| `invalid_review`: the file is not JSON, or its `project` is not a directory next to it | Correct the review file. |
| `invalid_path`: the name of the file has a character that Copperline cannot use. The report shows it as `?`. | Give the review file and its `.decisions` directory their earlier name. Each record has it in the member `review`. |
| `unreadable_review` | Make the review file readable. It can have 256 KiB. |
| `write_failed`, `unreadable_history` | Make the `.decisions` directory readable and writable. |
| `limit_exceeded` with a name: the history has 999 records | Use the way out below, and continue with a new review file. |
| `limit_exceeded` or `unreadable_directory` without a name | The directory of the project has more than 16 files that are reviews of this project or have a problem and a `.decisions` directory, more than 1024 files `*.review.json`, or such a file with a name of 128 bytes or more. Move such files out of it. |

Then run the undo again. It reopens each decision, and this stays in the history.

**The way out:** if a repair is not possible, move the review file and its `.decisions` directory together to another place, and keep them. The undo then starts. Copperline does not reopen a review that is not next to the project. If you put it back later, an old approval can apply again, so examine it first.

- Other files in the directory of the project have no effect on the undo. Their number and the length of their names have no limit, but one search reads 1 048 576 names at most.
- A file `*.review.json` with a problem and without a `.decisions` directory cannot have an approval, so it does not stop an undo. The report lists `invalid_review` and `unreadable_review` while the list has less than 16 files, and a person must examine them.
- A review of another project that exists next to this one has no effect. The report does not list it.
- If the project directory has a new name, its reviews name a directory that does not exist, so the undo does not start (`invalid_review`). Change `project` in each review first. **Limit:** if another directory has the old name now, Copperline sees them as reviews of that directory. The undo then starts, and it reopens nothing in them. An old approval can apply again if a person later gives the project its old name, or changes a review back.
- A review without decisions, or with a reopening of each one, does not stop an undo.
- A refused recovery adds no record. There is one exception: if a write fails after another review was reopened, that review stays open.
- When a recovery runs again after a stop, it adds no second record if nobody decided in between. `new_records` is then 0.

## Files

The state is in `<project>.copperline`, next to the project. KiCad does not see it, and a copy of the project does not contain it.

| Path | Content |
| --- | --- |
| `pending/` | The open transaction. There is at most one |
| `0001/` to `0999/` | The finished transactions (checkpoints) |
| `prepare-<n>/` | A preparation. It contains copies only, and the project is not changed yet |
| `lock` | The process that changes something keeps this empty file. A second one gets `transaction_busy`, or `transaction_pending` when the first one already has its transaction open. The system releases it when the process ends |
| `*/journal.json` | The paths, actions, SHA-256 hashes and new directories. It does not change after the start |
| `*/before/<n>` | The old file of entry `n` |
| `*/after/<n>` | The new file of entry `n`, before it moves into the project or after a recovery |
| `*/state-applied`, `state-restored`, `state-review` | The markers for the end of a change or a recovery |

A finished change removes each preparation that an interruption left. If all nine names are in use, the next change removes them first. Copperline never removes a preparation that has an old file.

Copperline does not delete a checkpoint. When you do not need one, delete its directory. A change, a recovery and an undo need a free number: they are refused after `0999` (`limit_exceeded`). Only the undo of `0999` itself is possible, because it keeps its number.

The boards of the project can have 128 MiB together. Each other file can have 16 MiB, and all other files 64 MiB. If the project has more, a change, a recovery and an undo are refused with `limit_exceeded`, and no file changes. Make the file smaller or move it out of the project, and run the command again.

## Steps of a change

1. Check the files. The project must have the hashes of the plan, no KiCad editor can have it open, and each old file must be writable. Take the lock, and compare all files of the project with the preview again, also those that the change does not contain.
2. Copy the new files to a `prepare-<n>` directory, check their hashes, write the journal, and flush them to the storage device.
3. Rename the directory to `pending`. This is the start of the transaction.
4. For each file, move the old file to `before`, read it again, and move the new file to its place.
5. Check all places, write the marker, and rename `pending` to the next number.

No step replaces or deletes the bytes of a project file. Each move refuses an existing destination. A new file on POSIX gets the permission bits of the file that it replaces. If a step fails, the same command puts the moved files back.

## Places and recovery

A recovery finds the place of each file from the files on the disk, not from a log.

| Place | Meaning | Recovery |
| --- | --- | --- |
| `before` | The project has the old state | Nothing |
| `moved` | The old file is in the transaction, and its place is empty | Move the old file back |
| `after` | The project has the new state | Move the new file out, then move the old file back |
| `unknown` | The file has other bytes, or it is a link, missing or damaged | Leave it for a person |

A recovery can stop at each step. Run `copperline tx <project>` again, and it continues from the places that it finds. An undo first renames the checkpoint to `pending`, so its interruption is visible too.

When a file is `unknown`, the other files go back and the state is `review`. The old bytes of that file stay in `before` if the change had moved it. The report gives its name there (`stored_as`). If you want the old file, move your file away and put the old file in its place.

An undo of a checkpoint also uses these rules. If you changed one file after the change, the undo restores only the other files. The report shows this before you confirm it.

## Limits

- The project and its parent directory must be on one volume (`different_volume`).
- A change has at most 256 files and 16 new directories. Two names that differ only in the case of letters are refused.
- The lock check finds a KiCad editor that has the project open at the start. It does not prevent a later start of KiCad. The hash checks before and after each move find a change of a file, but a program can still write to an open file after its move.
- A recovery needs a project that Copperline can read. For example, remove a link that was added to the project.
- On Windows, a program that reads a file stops its move for a short time. Copperline then [tries again](roundtrip-cli.md#files-in-use-on-windows), and the order of the moves stays the same. If the file stays in use, the change stops, and the recovery brings back each file that is not in use.
- Windows has no flush for the names in a directory. After a power failure, the last moves can be missing. The places show this, and the recovery uses them.
- An empty directory of a deleted file stays in the project.
- The history of a project, `.history` of KiCad and `.git`, is not read or changed. A sheet there is refused.

## Tests

| Test | Proof |
| --- | --- |
| `unit_project_tx` | Plans, refusals, damaged journals, checkpoints and undo, and the work before the first move |
| `unit_tx_faults` | A stop at each step of a change and of its recovery, a failure at each step, 400 random projects with random interruptions and work of a person, and a rename of the transaction or a move of a file at each moment of a report |
| `installed_tx` | The same stops with separate processes: the installed program recovers what the fault program left. Two reviews, a review of another project, a damaged history and a broken review: one reopening for each, also after a stop at each step of a recovery and of an undo. A history without a free name, a damaged history and a broken review with a history stop an undo and not a recovery. After the repair, the undo works |
| `unit_posix_faults`, `unit_win32_faults` | The moves, flushes and rights of the platform |
