# Review of the first release

The first release is version 1.0.0. [The release notes](release-notes-1.0.0.md) say what it does and what its limits are. Ticket [#27](https://github.com/Gopalzz-work/copperline/issues/27) makes the package. Ticket [#140](https://github.com/Gopalzz-work/copperline/issues/140) is this review, before the release. A person examines the package of [the example panel](../fixtures/panel/README.md) in KiCad, makes one edit, and signs the exact version. An agent cannot do these steps. It can only copy the words of the person into the records at the end.

**You need:** Windows with KiCad 10, `copperline.exe`, and the package directory `handoff`. Every other step of the workflow is automatic.

### Get the program and the package

Take both from **one** hosted run, of a revision that has version 1.0.0.

1. On GitHub, open **Actions**, **Copperline verification**, and select the branch `integration/phase-1`. Open the newest run. All its jobs must have passed.
2. At the end of the page, download `windows-engine-Release` and `engine-handoff`.
3. `windows-engine-Release` has `copperline.exe`. Put it in a new directory `review`.
4. `engine-handoff` has the package in the directory `evidence\handoff\package`. Copy this directory next to `copperline.exe`, and give the copy the name `handoff`. The file `evidence\handoff\result.json` has the `revision`, which you need later.
5. Open PowerShell in the directory `review`, and compare:

```powershell
.\copperline.exe --version
.\copperline.exe check handoff handoff
```

The first command must write `copperline 1.0.0`. The second one must have `"ok":true` and no `problems`. If it has `other_version`, the program and the package have different versions, for example because one of them is from a run before version 1.0.0. Then download both again from one run.

The example is synthetic. Your signature says that you examined this schematic package. It gives no permission to make a board, to order parts or to publish something.

## 1. Look at the package

1. Open `handoff\HANDOFF.html`. The first lines say "draft" and that nothing blocks.
2. Open `drawings/index.html` from the list. Follow these three signals from page to page, and write each place that is not clear:
   - The 5 V input from J1 through Q1 to U1
   - The knob signal `KNOB_A` from SW1 to U2
   - Monitor A from V5 to TP4
3. Read `assumptions.md`.

## 2. Make one edit in KiCad

1. Copy the directory `handoff\panel` to your desktop. Do not work in the package.
2. Open `panel.kicad_pro` in the copy, and open the schematic.
3. On the sheet `POWER`, add a text, for example "Reviewed in KiCad". Do not move a part, because a wire can stay behind. Do not change a value, a connection, or the name of a sheet or a net: the checks find that, and then the package is not complete.
4. Save and close KiCad. Keep this copy: the next section makes a new package from it.

### Make the new package

An agent can do this part. It needs Ubuntu 24.04 (x86-64), for example in WSL on the same computer, and a clone of this repository that Ubuntu made. Use the revision that made the first package (`git checkout <revision>`). The tested versions are KiCad 10.0.9, ngspice 42 and OpenModelica 1.28.

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends ca-certificates curl gpg gcc cmake ninja-build ngspice
bash .github/checks/kicad-linux.sh
curl -fsSL https://build.openmodelica.org/apt/openmodelica.asc | sudo gpg --dearmor -o /usr/share/keyrings/openmodelica.gpg
echo "deb [arch=amd64 signed-by=/usr/share/keyrings/openmodelica.gpg] https://build.openmodelica.org/apt noble stable" | sudo tee /etc/apt/sources.list.d/openmodelica.list
sudo apt-get update
sudo apt-get install -y --no-install-recommends omc

cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine
cmake -DCLI=build/engine/copperline -DPROJECT=<edited-copy> -DOUTPUT=<new-directory> -P fixtures/panel/package.cmake
```

In WSL, the desktop of Windows is `/mnt/c/Users/<user>/Desktop`. `<new-directory>` must not exist. The last command needs approximately two minutes. It stops with an error if the package is not complete, and `<new-directory>/handoff.json` has the reason. The new package is `<new-directory>/handoff`.

Check that your text is in the new package. This command must name `panel/power.kicad_sch` and one drawing:

```sh
grep -rl "Reviewed in KiCad" <new-directory>/handoff
```

Copy the new package to Windows, next to `copperline.exe`, with another name than `handoff`.

The new package has your edit, new drawings and new results, and a new manifest. A decision for the first package is not valid for it.

An agent tried the build and the package command in WSL with version 1.0.0 and these versions of the tools. The edit was a text that the agent wrote in the file and that `kicad-cli` 10.0.9 saved on Windows. The package was complete. KiCad was already in this WSL, so `kicad-linux.sh` was not tried there. This trial does not replace your review.

## 3. Make your key

You do this one time. Use the steps for Windows in [Set up one computer](review.md#set-up-one-computer). The key needs a password. Do not give the password to an agent.

The administrator window must be of the same Windows account. If your computer has another account for the administrator, `$HOME` is a different directory there, so write the full path of `copperline-key.pub`.

## 4. Approve and sign

Put `copperline.exe` next to the directory of the new package, and not in it, because the check reports each unknown file. Open PowerShell as a normal user in the directory of the package. Use the name that you wrote in the list of approvers.

```powershell
..\copperline.exe review panel.review.json
..\copperline.exe review panel.review.json --approve all --manifest <digest> --person <name> --reason "Examined in KiCad"
..\copperline.exe review panel.review.json --sign 1 --key $HOME\copperline-key
```

1. The first command shows `manifest`. Compare it with the one in `HANDOFF.html`. Use it in the second command. The result is one long line. This command shows only the digest: `(..\copperline.exe review panel.review.json | ConvertFrom-Json).manifest`
2. The second command prepares a record. The number for `--sign` is `record.sequence` in its result. It is 1 in a new package.
3. The third command shows what you sign, and then it asks for the password with `Enter passphrase:`. The window shows no characters while you type. After the signature, `record.signature` is `valid`. With `no_approvers`, the list of [section 3](#3-make-your-key) is missing on this computer, and nothing is signed.
4. If you do not agree with an item, use `--reject <item> --person <name> --reason "..."` and do not sign.

Then write the approved package:

```powershell
..\copperline.exe generate handoff panel.review.json --output ..\handoff-approved --require approved
..\copperline.exe check handoff ..\handoff-approved --require approved
```

Without a valid signature, the first command writes nothing and gives `not_approved`. After a later change of the package, make the package and the signature again. If only the version of the program is different, run `generate handoff` again. The manifest and the signature then stay valid, because the version is not a part of the manifest.

An agent tried all commands of this section on Linux with version 1.0.0, a temporary key and a temporary list of approvers that only the trial could see. Each command gave the result that this guide says. The signature on Windows was not tried in this way: there, `unit_authority_faults` tests the method with a list of its own.

## 5. Decide and release

The maintainer does these steps, or an agent does one of them after a separate yes of the maintainer for that step. Do them in this order. The commands need [`gh`](https://cli.github.com) and a login. Each one also has a way in the browser. An agent uses the GitHub App of this repository, and not the login of the maintainer. If the App has no permission for a step, the maintainer does that step.

1. **Decide about the exceptions.** Read [the list for the maintainer](release-exceptions-1.0.0.md). Write the decision in the [human review record](manual-review-c11.md#human-review-record).
2. **Read the texts of the release.** Correct what the decisions changed in [the release notes](release-notes-1.0.0.md) and [the changelog](../CHANGELOG.md).
3. **Open the pull request into `main`.** In the browser: **Pull requests**, **New pull request**, base `main`, compare `integration/phase-1`, **Create pull request**. Or:

   ```powershell
   gh pr create -R Gopalzz-work/copperline --base main --head integration/phase-1 --title "Release 1.0.0: the schematic program" --body "Phase 1. See docs/release-notes-1.0.0.md. Issue #140."
   gh pr checks <number> -R Gopalzz-work/copperline --watch
   ```

4. **Merge it** when "Copperline required checks" is green. In the browser: **Merge pull request** with the type **Create a merge commit**. Or, with the commit that you examined:

   ```powershell
   gh pr view <number> -R Gopalzz-work/copperline --json headRefOid
   gh pr merge <number> -R Gopalzz-work/copperline --merge --match-head-commit <commit>
   gh pr view <number> -R Gopalzz-work/copperline --json mergeCommit
   ```

   `<commit>` is the full `headRefOid` with 40 characters. The last command shows the full merge commit for the next steps.

5. **Get the files.** Wait until the run of the merge commit on `main` is green. Download its artifact `windows-engine-Release`. In the browser: **Actions**, **Copperline verification**, branch `main`. Or:

   ```powershell
   gh run list -R Gopalzz-work/copperline --branch main --limit 3 --json databaseId,headSha,conclusion
   gh run download <run> -R Gopalzz-work/copperline -n windows-engine-Release -D release
   cd release
   .\copperline.exe --version
   (Get-FileHash .\copperline.exe -Algorithm SHA256).Hash.ToLower()
   Get-Content .\copperline.exe.sha256
   .\copperline.exe check handoff <directory of handoff-approved> --require approved
   ```

   `<run>` is the `databaseId` of the run whose `headSha` is the full merge commit. The version must be `copperline 1.0.0`. The two hashes must be equal. The last command must have `"ok":true`.
6. **Publish.** Attach exactly two files: `copperline.exe` and `copperline.exe.sha256`. In the browser: **Releases**, **Draft a new release**, new tag `v1.0.0` on the merge commit, title `Copperline 1.0.0`, attach the files, **Publish release**. Or, in the directory `release`:

   ```powershell
   gh release create v1.0.0 .\copperline.exe .\copperline.exe.sha256 -R Gopalzz-work/copperline --target <merge commit> --title "Copperline 1.0.0" --notes "Release notes: https://github.com/Gopalzz-work/copperline/blob/v1.0.0/docs/release-notes-1.0.0.md"
   ```

   The text of the release is a link, because the links in the release notes work only in the repository.
7. **Check the published files.** The hash must be the one of step 5.

   ```powershell
   gh release download v1.0.0 -R Gopalzz-work/copperline -D published
   (Get-FileHash .\published\copperline.exe -Algorithm SHA256).Hash.ToLower()
   ```

## What the tests show before the review

| Demonstration | Test |
| --- | --- |
| Brief, native schematic, scoped edit, part evidence, calculations, KiCad checks, ngspice and OpenModelica through the installed command line and MCP | `real_handoff_complete` |
| Replay of the calculations from the package only, without KiCad, a simulator, a provider or a network | `real_handoff_complete` |
| Old stock response, failed measurement and wrong fact in the drawings. The package says incomplete. | `real_handoff_blocked` |
| Missing model. There is no package. | `real_handoff_blocked` |
| A person changed a value, a rule or the class of a net, and no requirement names it. The package says incomplete. | `real_handoff_edited` |
| Forged page, list or mark | `unit_handoff`, `installed_handoff` |
| Changed approved file, and an approval of an earlier revision | `unit_handoff` with an invented approver (`superseded`) |
| Interrupted copy | `real_handoff_complete`, `installed_handoff` |
| An agent cannot sign, and a record without a signature is not an approval | `unit_authority_faults`, `installed_handoff`, `real_handoff_complete` |
| K1 to K4 with two real KiCad releases | `real_handoff_upgrade` |

### K1 to K4 on the example

| Test | Result |
| --- | --- |
| K1 | The project records KiCad 10.0.8. Copperline selects it also when 10.0.9 is first in the path and after the project moved. Without 10.0.8, it stops with `recorded_missing`. |
| K2 | From 10.0.8 to 10.0.9, no design file is written again. Only the toolchain record changes. |
| K3 | 6 sheets, 30 parts and 82 pins are compared, with nested sheets, a dual amplifier and symbols of the project. There is no difference. |
| K4 | Refused: another digest, an old preview, a missing build, a missing library and another pin map. No copy is made, and the original keeps its bytes. |
| Adoption and way back | The digest of the preview adopts the copy. `--back` finds the original, and KiCad 10.0.8 still opens it. |
| Approvals | The decision for the old schematic becomes obsolete in the preview. The package of the new project has no decision. |

The reports of a run are in the artifact `engine-handoff` of the hosted checks.

## Evidence that needs a real board

No board exists. These rows stay open after the approval: each `bench:` method of `requirements.json`, the open obligations of the constraints report, and the current of the track from J1 during a short circuit (assumption A-08). The [Phase 2 specification](specs/2026-12-22-phase-2-pcb.md) continues from there.

## Record

A person fills these tables, or an agent copies the words of the person with a link to them. An agent wrote the entries below from [the answers of the maintainer](https://github.com/Gopalzz-work/copperline/issues/140#issuecomment-8210118915), the signed package and its files.

| Tracing | Clear or not clear | Remarks |
| --- | --- | --- |
| 5 V input, J1 to U1 | Clear | |
| `KNOB_A`, SW1 to U2 | Clear | |
| Monitor A, V5 to TP4 | Clear | |

| Step | Result | Date | Person |
| --- | --- | --- | --- |
| Package opened in KiCad, with the version of KiCad | Done with KiCad 10. The exact version is not recorded | 2026-12-27 | Maintainer |
| Edit made, and it is in the new package | Done: the text "Reviewed in KiCad" on the sheet `POWER` | 2026-12-27 | Maintainer |
| Manifest that was signed | `33b69d0c5c2414c1ecccecb6d6300cd6b40d15d2f7bc0ce3b683bb5620dc5807`. `check handoff --require approved` gives `"ok":true` and `"mark":"approved"` on Windows | 2026-12-30 | Maintainer |
| Decision | Approved: parts, assumptions and schematic. [The exceptions](release-exceptions-1.0.0.md) are accepted | 2026-12-30 | Maintainer |
| Yes to merge into `main` | Yes | 2026-12-30 | Maintainer |
| Yes to publish the release | Yes | 2026-12-30 | Maintainer |
| Yes to merge and publish after the correction of the long `PATH` | Yes | 2026-12-30 | Maintainer |
| Yes to publish with one more documented limit: some commands with `--output` do not check if the place is in an installed library | Yes | 2026-12-31 | Maintainer |

### Publication

An agent did these steps after the yes of the maintainer, and wrote them in [a comment on #140](https://github.com/Gopalzz-work/copperline/issues/140#issuecomment-8240608315).

| Step | Result |
| --- | --- |
| Merge into `main` | [#190](https://github.com/Gopalzz-work/copperline/pull/190), merge commit `8d059df452fccaef6babc23fa47c0849b8306c0f`, 2026-12-31 |
| Hosted run of the merge commit | [52875214502](https://github.com/Gopalzz-work/copperline/actions/runs/52875214502), green |
| `copperline.exe` of this run | `copperline 1.0.0`, SHA-256 `172fa0bc4e27481f460d9eaf25cac3deba1dc6f30ff80dcbb47d8af796bd6b54` |
| Signed package with this program | `check handoff --require approved` gives `approved` and no problems |
| Release | [v1.0.0](https://github.com/Gopalzz-work/copperline/releases/tag/v1.0.0), 2026-12-31. The published files are identical to the tested files |

### Faults found after the publication

The published files do not change. The review of the join into Phase 2 found these faults in version 1.0.0, and the join corrects them.

| Fault in version 1.0.0 | Effect |
| --- | --- |
| `generate review` of a project with a missing sheet file does not examine the directory for temporary files, also not after an incomplete search | With `TMPDIR`, `TMP` or `TEMP` in the libraries of another KiCad, the private copy is there until the end of the command |
| `roundtrip` and `generate schematic` start KiCad with such a directory for temporary files | KiCad can make its temporary files there |
| `simulate system` does not examine the directory for temporary files | Its private directory is there until the end of the command |
| `simulate circuit`, `simulate variation` and `simulate system` do not examine `--output` | The evidence can be in the libraries. The release notes state this limit |

No file of the libraries is changed in these cases. To prevent them with version 1.0.0, set these variables to a directory outside each KiCad.
