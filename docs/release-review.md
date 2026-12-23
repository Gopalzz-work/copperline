# Review of the first release

Ticket [#27](https://github.com/Gopalzz-work/copperline/issues/27) makes the package. Ticket [#140](https://github.com/Gopalzz-work/copperline/issues/140) is this review, before the release. A person examines the package of [the example panel](../fixtures/panel/README.md) in KiCad, makes one edit, and signs the exact version. An agent cannot do these steps and must not fill the records at the end.

**You need:** Windows with KiCad 10, `copperline.exe`, and the package directory `handoff`. A hosted run of the checks has both as downloads at the end of its page. The artifact `windows-engine-Release` has the program. The artifact `engine-handoff` has the package in the directory `evidence\handoff\package`: copy this directory and give the copy the name `handoff`. Every other step of the workflow is automatic.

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

An agent can do this part. It needs Ubuntu 24.04 (x86-64), for example in WSL on the same computer, and a clone of this repository that Ubuntu made. Use the revision that made the first package. The tested versions are KiCad 10.0.9, ngspice 42 and OpenModelica 1.28.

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

In WSL, the desktop of Windows is `/mnt/c/Users/<user>/Desktop`. The last command stops with an error if the package is not complete, and `<new-directory>/handoff.json` has the reason. The new package is `<new-directory>/handoff`. Copy it to Windows.

It has your edit, new drawings and new results, and a new manifest. A decision for the first package is not valid for it.

## 3. Make your key

You do this one time. Use the steps for Windows in [Set up one computer](review.md#set-up-one-computer). The key needs a password. Do not give the password to an agent.

## 4. Approve and sign

Put `copperline.exe` next to the directory of the new package, and not in it, because the check reports each unknown file. Open PowerShell as a normal user in the directory of the package. Use the name that you wrote in the list of approvers.

```powershell
..\copperline.exe review panel.review.json
..\copperline.exe review panel.review.json --approve all --manifest <digest> --person <name> --reason "Examined in KiCad"
..\copperline.exe review panel.review.json --sign 1 --key $HOME\copperline-key
```

1. The first command shows `manifest`. Compare it with the one in `HANDOFF.html`. Use it in the second command.
2. The third command shows what you sign, and then it asks for the password.
3. If you do not agree with an item, use `--reject <item> --person <name> --reason "..."` and do not sign.

Then write the approved package:

```powershell
..\copperline.exe generate handoff panel.review.json --output ..\handoff-approved --require approved
..\copperline.exe check handoff ..\handoff-approved --require approved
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

A person fills these tables, or an agent copies the words of the person with a link to them.

| Tracing | Clear or not clear | Remarks |
| --- | --- | --- |
| 5 V input, J1 to U1 | Pending | |
| `KNOB_A`, SW1 to U2 | Pending | |
| Monitor A, V5 to TP4 | Pending | |

| Step | Result | Date | Person |
| --- | --- | --- | --- |
| Package opened in KiCad, with the version of KiCad | Pending | | |
| Edit made, and it is in the new package | Pending | | |
| Manifest that was signed | Pending | | |
| Decision | Pending | | |
| Yes to merge into `main` | Pending | | |
| Yes to publish the release | Pending | | |
