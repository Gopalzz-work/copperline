# Exceptions for the maintainer: version 1.0.0

**Status: the maintainer accepted this list for version 1.0.0 on 30 December 2026.** The [human review record](manual-review-c11.md#human-review-record) has the decision. No person with knowledge of C has reviewed the code (item 23). This list explains the exceptions and the accepted risks of [the manual C11 review](manual-review-c11.md) for a person who does not program in C. Each recommendation is the proposal of an agent. The decision is only in the record. Where the review says "accepted risk", an agent wrote that before the decision.

- An **exception** is a place where Copperline does not follow a rule for safe C programs.
- **"Accept"** means: good enough for version 1.0.0 of a desktop program that checks drawings. It does not mean that the program is suitable for a safety function.
- The decision for version 1.0.0 is made. The [text at the end](#text-for-the-decision) was the proposal for it.

## A. Exceptions from coding rules

### 1. No "assert" stops in the program

- **Simple:** The rule wants built-in alarms that stop the program. Copperline checks each input and gives a clear error instead.
- **Risk:** Low. An internal mistake that no check and no test covers can continue without an alarm.
- **Recommendation:** Accept. A clear error is better for the user than a program that stops.
- **Record:** [rule 5](manual-review-c11.md#rule-5-assertion-inventory-and-desktop-exception)

### 2. Pointers to functions

- **Simple:** Some parts of the program get told which small routine to use. The rule forbids this, because it is more difficult to follow. The old table of the review says that there are no such pointers. That is true only for the first 11 files.
- **Risk:** Low. A reader or a tool can miss one path. Each place has a small, fixed set of routines.
- **Recommendation:** Accept.
- **Record:** [#24](manual-review-c11.md#ticket-24-inventory-and-evidence), [#14](manual-review-c11.md#ticket-14-inventory-and-evidence), [#16](manual-review-c11.md#ticket-16-inventory-and-evidence), [#15](manual-review-c11.md#ticket-15-inventory-and-evidence), [#23](manual-review-c11.md#ticket-23-inventory-and-evidence)

### 3. Large work areas that many parts can reach (158 marks)

- **Simple:** The program reserves its memory at the start and does not ask for more later.
- **Risk:** Low while one process does one task at a time, as now. It becomes a real fault if somebody later runs two tasks at the same time in one process. Windows can count about 1.1 GB as reserved for each running copy.
- **One known second thread:** on Windows, the reaction to Ctrl+C in a variation study runs in its own thread. It sets only one flag and does not use the work areas.
- **Recommendation:** Accept. Condition: no other thread without a new review.
- **Record:** [all annotations](manual-review-c11.md#all-analyzer-annotations-of-version-100), [#162](manual-review-c11.md#ticket-162-inventory-and-evidence)

### 4. One shared work area for all commands

- **Simple:** Each command uses the same piece of memory for its own data. Without this, the program would be too large for Windows.
- **Risk:** Low. A mistake would mix the data of two commands. One process runs one command, and no code reads the area of another one.
- **Recommendation:** Accept. Condition: as item 3.
- **Record:** [shared command storage](manual-review-c11.md#shared-command-storage)

### 5. Functions with inputs of the same kind next to each other (1,036 marks)

- **Simple:** A programmer can exchange two inputs, for example two positions, and the compiler does not see it.
- **Risk:** Low to medium. Because of the number, no person has examined each one. Only the tests find such an exchange.
- **Recommendation:** Accept for 1.0.0. Do not accept more of them without a reason in later work.
- **Record:** [all annotations](manual-review-c11.md#all-analyzer-annotations-of-version-100)

### 6. Reaction to Ctrl+C, an end signal or a closed output

- **Simple:** The program catches the signal, writes only a note, and stops the other programs afterwards in its normal code.
- **Risk:** Low. Mistakes in this type of code are rare but difficult to find. No test uses a real Ctrl+C on Windows.
- **Recommendation:** Accept. If you use variation studies on Windows, do the Ctrl+C test of [#140](https://github.com/Gopalzz-work/copperline/issues/140).
- **Record:** [analyzer exceptions](manual-review-c11.md#reviewed-analyzer-exceptions), [#24](manual-review-c11.md#ticket-24-inventory-and-evidence), [#16](manual-review-c11.md#ticket-16-inventory-and-evidence), [#23](manual-review-c11.md#ticket-23-inventory-and-evidence)

### 7. System functions that are not safe with more threads (7 marks)

- **Simple:** Five functions of the system are safe only if one thread uses them: `getenv`, `setenv`, `unsetenv`, `readdir` and `gmtime`. Copperline has one thread for its work. The second thread of item 3 does not call them.
- **Risk:** Low, with the same condition as item 3.
- **Recommendation:** Accept.
- **Record:** [analyzer exceptions](manual-review-c11.md#reviewed-analyzer-exceptions), [all annotations](manual-review-c11.md#all-analyzer-annotations-of-version-100)

### 8. Two marks for style (2 marks)

- **Simple:** The code switches off two rules for readability in `expectation.c`: a choice in a choice, and an output parameter. The current policy does not even use these rules.
- **Risk:** Very low.
- **Recommendation:** Accept. An agent can remove the two marks later.
- **Record:** [all annotations](manual-review-c11.md#all-analyzer-annotations-of-version-100)

## B. Accepted risks

### 9. The short digests find accidents, not a person who cheats

- **Simple:** They show that a file changed by accident. A person with bad intentions can make a false file with an equal digest.
- **Risk:** Low. The signature and the package use a strong digest (SHA-256), not this one.
- **Recommendation:** Accept.
- **Record:** [#8](manual-review-c11.md#ticket-8-inventory-and-evidence), [#9](manual-review-c11.md#ticket-9-inventory-and-evidence), [#12](manual-review-c11.md#ticket-12-inventory-and-evidence), [#18](manual-review-c11.md#ticket-18-inventory-and-evidence), [#16](manual-review-c11.md#ticket-16-inventory-and-evidence), [#21](manual-review-c11.md#ticket-21-inventory-and-evidence), [#20](manual-review-c11.md#ticket-20-inventory-and-evidence), [#23](manual-review-c11.md#ticket-23-inventory-and-evidence), [#162](manual-review-c11.md#ticket-162-inventory-and-evidence), [reference circuits](manual-review-c11.md#reference-circuit-additions)

### 10. An administrator, or a program that knows the password, can sign

- **Simple:** The signature proves that somebody knew the password. It does not prove that you read the design. The history also does not show that somebody removed its newest entries.
- **Risk:** Medium. It depends on you.
- **Recommendation:** Accept, if you never give the password or administrator rights to an agent.
- **Record:** [#25](manual-review-c11.md#ticket-25-inventory-and-evidence)

### 11. A file can change after a check

- **Simple:** A check is true for the moment of the check.
- **Risk:** Low.
- **Recommendation:** Accept. Do `check handoff` again before you use or send a package.
- **Record:** [#27](manual-review-c11.md#ticket-27-inventory-and-evidence), [#26](manual-review-c11.md#ticket-26-inventory-and-evidence)

### 12. KiCad can start during a change, and Windows can lose the last step after a power failure

- **Simple:** Copperline looks for an open KiCad only at the start of a change. It does not compare the content of a board.
- **Risk:** Medium for the edit commands, because a save in an open KiCad can overwrite the change. A recovery command exists.
- **Recommendation:** Accept. Close KiCad before `eval --apply`, and keep the project in Git or a backup.
- **Record:** [#17](manual-review-c11.md#ticket-17-inventory-and-evidence)

### 13. The check of the findings knows KiCad 10.0.9 and only a part of its libraries

- **Simple:** Copperline knows what KiCad 10.0.9 reads for each finding. A later KiCad can read more. KiCad gives no message for some faults. If somebody changes an installed library, for example `Device.kicad_sym`, Copperline does not always see it, and an old finding can stay "unchanged".
- **Risk:** Medium. A new fault can stay without a message in these known cases.
- **Recommendation:** Accept, because the release notes name the limits. After a change of an installed library, examine its findings in KiCad. Do not add a new KiCad version without a new examination.
- **Record:** [#22](manual-review-c11.md#ticket-22-inventory-and-evidence), [#162](manual-review-c11.md#ticket-162-inventory-and-evidence), [installed libraries](schematic-check.md#rules-with-an-installed-library)

### 14. Some nets and hidden pins can give a different result in two runs

- **Simple:** In rare drawings, KiCad names another object in each run, or gives a finding in one run only. Copperline cannot always correct this.
- **Risk:** Low to medium. Usually you get an unnecessary question. In the cases of item 13, a fault can be missed in one run.
- **Recommendation:** Accept.
- **Record:** [#158](manual-review-c11.md#ticket-158-inventory-and-evidence), [faults that KiCad does not report](schematic-check.md#faults-that-kicad-does-not-report)

### 15. Files that another program uses on Windows, and FAT drives

- **Simple:** If, for example, a virus scanner holds a file for more than two seconds, a private work directory stays on the disk. If another program moves a private file out of this directory during the cleanup, the file stays at its new place, and Copperline does not report it. Before it removes a file, Copperline compares its identity. On a FAT drive, for example many USB sticks, a new file can have the identity of the old one, so this protection is weaker there.
- **Risk:** Low. The directory or the moved file can have data of your project. The error names the directory.
- **Recommendation:** Accept. Work on an NTFS drive.
- **Record:** [#167](manual-review-c11.md#ticket-167-inventory-and-evidence)

### 16. A stop signal can leave a private directory

- **Simple:** If you stop a simulation, a work directory can stay on the disk.
- **Risk:** Low, as item 15.
- **Recommendation:** Accept.
- **Record:** [#21](manual-review-c11.md#ticket-21-inventory-and-evidence)

### 17. The stock check does not judge if the data is real or new enough for you

- **Simple:** An invented or old stock list can give the result "sufficient". The report says where the data came from.
- **Risk:** Medium for a purchase. None for the example, because all of its parts are invented.
- **Recommendation:** Accept for 1.0.0. Read `origin` and the date before you buy something.
- **Record:** [#10](manual-review-c11.md#ticket-10-inventory-and-evidence)

### 18. The import of data sheets

- **Simple:** It finds only some forms of a password in a file, and it believes the date and the source that you state. After a failed write it can, in a very rare case, delete a file that another program put at the same place.
- **Risk:** Low.
- **Recommendation:** Accept.
- **Record:** [#9](manual-review-c11.md#ticket-9-inventory-and-evidence)

### 19. The size of texts in drawings is an estimate

- **Simple:** Wide letters can touch other things, and some tables are not checked.
- **Risk:** Low. You see it in the drawing.
- **Recommendation:** Accept.
- **Record:** [#14](manual-review-c11.md#ticket-14-inventory-and-evidence), [#15](manual-review-c11.md#ticket-15-inventory-and-evidence)

### 20. The fault calculation knows only the parts and paths that the model states

- **Simple:** A dangerous path through a part that the model does not describe is not found.
- **Risk:** Medium, if somebody reads the result as a safety proof.
- **Recommendation:** Accept, because each report says so. Never use it as a safety proof.
- **Record:** [#19](manual-review-c11.md#ticket-19-inventory-and-evidence)

### 21. ngspice and OpenModelica are not locked in

- **Simple:** A simulation model is code. OpenModelica makes a program from it, and this program runs as your user: it can read what you can read, and Copperline does not block the network. ngspice also runs as your user. Copperline limits the time, the memory and the size of the output, and refuses models with some commands. On macOS, there is no limit for the memory. These limits are not a sandbox, so they do not stop a model with bad intentions.
- **Risk:** Low with your own models. High with models from unknown persons.
- **Recommendation:** Accept. Use only models from sources that you trust.
- **Record:** [#20](manual-review-c11.md#ticket-20-inventory-and-evidence), [#21](manual-review-c11.md#ticket-21-inventory-and-evidence), [isolation](system-simulation.md#isolation)

### 22. The agent server has some open cases

- **Simple:** The server reads only below the directory that you give it, but some rare cases for paths, for a stop and for Windows stay open.
- **Risk:** Low to medium. The server cannot change the project or approve something.
- **Recommendation:** Accept. Give it only the project directory, not your complete disk.
- **Record:** [#24](manual-review-c11.md#ticket-24-inventory-and-evidence), [paths](mcp-server.md#paths), [cancellation](mcp-server.md#cancellation), [Windows](mcp-server.md#windows)

## C. Missing work

### 23. No person with knowledge of C has reviewed the code

- **Simple:** Only agents and automatic tools have read the code.
- **Risk:** Medium. This is the largest open point. Tools do not find each logical mistake.
- **Recommendation:** If you release without such a review, say so in the decision. Do not write "reviewed".
- **Record:** [human review record](manual-review-c11.md#human-review-record)

### 24. The need for stack memory was not measured with the Windows compiler

- **Simple:** The memory for nested tasks was measured on Linux only. The Windows tests pass, but the reserve is not known.
- **Risk:** Low. The largest measured need is about 31 KB. The usual limit of a Windows program is 1 MB.
- **Recommendation:** Accept.
- **Record:** [#12](manual-review-c11.md#ticket-12-inventory-and-evidence), [#16](manual-review-c11.md#ticket-16-inventory-and-evidence), [#17](manual-review-c11.md#ticket-17-inventory-and-evidence), [#15](manual-review-c11.md#ticket-15-inventory-and-evidence), [#21](manual-review-c11.md#ticket-21-inventory-and-evidence), [#20](manual-review-c11.md#ticket-20-inventory-and-evidence), [#23](manual-review-c11.md#ticket-23-inventory-and-evidence)

## Text for the decision

This was the proposed text. The record has the decision. If you agree, write this text in the [human review record](manual-review-c11.md#human-review-record), or confirm it to an agent that writes it with a link to your words. Change the numbers if you do not accept an item.

> For version 1.0.0, I accept the exceptions and risks 1 to 22 and 24 of `docs/release-exceptions-1.0.0.md` at commit `<commit>`. No person with knowledge of C has reviewed the code (23). I release without this review. `<name>`, `<date>`
