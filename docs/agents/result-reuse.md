# Reuse of a result

Workflow: [verify.yml](../../.github/workflows/verify.yml). Program: [reuse.mjs](../../.github/checks/reuse.mjs). Test: [reuse-test.mjs](../../.github/checks/reuse-test.mjs).

New text in a document does not change the result of a check. If this is the only difference from an earlier complete run, the jobs do not run again, and `Copperline required checks` names the earlier run. Each value that is not known gives a complete run.

## When a complete run is necessary

- Always on `main`, on `integration*` and `release*` branches, for a tag, for a merge group and for each second attempt. So "Re-run all jobs" is the way to get a complete run by hand.
- If one input is different or not known, or if GitHub does not answer.
- If the three systems do not find the same earlier run.

## The inputs

| Input | How it is compared |
| --- | --- |
| Files of the commit | The Git tree: the mode, the type, the hash and the path of each file. Only one difference is permitted: new text in a document of [not-inputs.txt](../../.github/checks/not-inputs.txt). See "The only permitted difference". |
| Files that are no input | Each job removes them from its checkout before it starts. A check that reads one of them fails, also in the first complete run. A new file is an input until the list names it. |
| The merge commit and the base of a pull request | `portable` uses the merge commit, and `performance` compares with the base. Each of them, and the head, must obey the same rule. |
| Runner image, with its compilers, CMake, Node.js, Xcode and Visual Studio | `ImageOS` and `ImageVersion` |
| Ubuntu packages | The version and the SHA256 of each package that the jobs can install, with all dependencies. A job also compares each package that it installed with this list. |
| OpenModelica | The package list of its server, and the version and the SHA256 of each Ubuntu package that `omc` needs |
| Homebrew | The versions of `jq`, `ninja` and `ccache`, and of all that they need. A job without `ccache` does not record it. |
| MSYS2 | The versions of all packages. A job that did not change the MSYS2 packages of the image does not record them. |

At its end, each job writes these values in the name of a step: `Environment image=... apt=...`. GitHub keeps this name with the result of the job, and a job of another run cannot change it.

## The only permitted difference

All of these must be true for each file that is different from the earlier run:

- The list names it, or its directory.
- The earlier commit has a file with the same path, so there is no new, deleted or renamed file.
- It is a normal file (mode 100644) in both commits: no program, no link and no submodule.
- Its name does not start with `.git`, also in capital letters, so the attributes and the ignored files do not change.
- Its new text is UTF-8, has no CR and no zero byte, and has at most 1 MiB (1,048,576 bytes).
- At most 50 documents are different.

The attributes must also be simple. Each `.gitattributes` file of the commit, in each directory, can have only `text`, `-text`, `eol=lf` and `whitespace`. A line that has another form, for example a macro (`[attr]`) or a pattern in quotation marks, is not permitted. If you add another attribute, no result is used until you add it to `attributeLine` in `reuse.mjs`. Add it only if plain text always gives a clean checkout with it.

The first design compared only the inputs and ignored all other files. Three reviews each found a commit for which a complete run is red but the decision used an earlier result: two names with different capital letters, a file and a directory, and line ends or short names that make `git status` not clean. This rule permits less instead: all that is not the text of a document was in a run that is green. A fourth review showed that this is not sufficient for attributes, because with `ident` or `working-tree-encoding` the text decides if the checkout is clean. So the rule also limits the attributes. A new or a deleted document now needs a complete run. That is the price.

These are all things of a commit or an event on which a check depends, and which are not an input file:

| A check depends on | Where | Why the result is the same |
| --- | --- | --- |
| Clean `git status` | `revision-guard`, `reuse.mjs` | Attributes, modes, links and names are equal to those of the green run. The rule permits only attributes with which plain text without CR is always clean. |
| `core.autocrlf`, `core.eol` | Settings of Git, different on the three systems (`true` on Windows) | They change LF to CRLF in the checkout, and Git changes it back before it compares. `reuse-test.mjs` tests each pair of values that Git permits. |
| `info/attributes`, global and system attributes | Settings of Git, from the image | The decision asks Git on each system for all attributes of each changed document (`git check-attr`). It permits only `text`, `eol`, `whitespace` and `diff`. Git for Windows has only `diff` there. |
| Filter driver, for example LFS | Settings of Git, installed on the images | A driver runs only for a file with the attribute `filter`, and this attribute is not permitted. |
| Names of the files | `unit_script_policy`, Windows and macOS checkouts | All names are equal: capital letters, Unicode forms, short names, long paths and names that Windows does not permit. |
| List of the files with `git ls-files` | Self-tests that copy the repository, `ccache.ps1` | They leave out the removed files, and all names are equal. |
| Text of a document | No check | The file is not in the checkout. `docs/agent-guide.md` and the other documents that a check reads are inputs. |
| Hash of the commit and of the tree | `git rev-parse` in the evidence, `CANDIDATE_REVISION` | The checks only compare it with itself and write it in a report. |
| Message, author, date and parents | No check | No script reads them. Only `performance` uses the parents, see the row about the history. All other checkouts have one commit. |
| Size | `git fetch`, time limit of a job | At most 50 documents of 1,048,576 bytes change. |
| Submodules | No check | The repository has none, and a new one is another mode. |
| Merge commit | `portable` | It must obey the rule itself. |
| `github.event.pull_request.base.sha` | `performance` | The base must obey the rule itself. So the head and the base are equal except for documents, and the benchmark would compare equal programs. The earlier run is a manual run or a push, and it compared the engine with another earlier one: see the row about the history. |
| History and the branches `integration/phase-<n>` and `main` | `performance` in a run without a base, [engine-before.sh](../../.github/checks/engine-before.sh) | The engine of the change is equal, and the earlier run compared it with an earlier engine. That engine can be another one if a branch moved. The integration branches and `main` always do a complete run. |
| Workflow file | GitHub | It is an input. GitHub takes it from the merge commit or from the branch, and both obey the rule. |
| Name of the branch | Compiler cache of MSVC | `main` compiles without the cache, but `main` never uses a result. |
| Number of the run | Random seed of `performance.mjs` | It is different in each run. See "Risks". |
| Event and rights of the token | No check | No check uses the token or the name of the event. |

The removal of the documents must not hide a fault from a complete run. So before the removal, each job compares all names of the commit without capital letters and Unicode forms, and it requires that the complete checkout is clean. `git read-tree HEAD` comes before `git status`, so that Git compares the content of each file.

If you add a check that depends on something else of the commit or the event, add a row here. Only a review finds such a check. `reuse-test.mjs` finds a new CMake list of the directories with documents.

## The decision

The job `reuse` runs on each of the three systems. It asks GitHub for the successful runs of this workflow in this repository in the last three days, from `push` and `workflow_dispatch` only. It accepts a run if all of these are true:

1. The files at its commit have only the permitted difference. Git calculates this. The run does not state it.
2. Each job of the run has the result `success`. A run that used an earlier result has skipped jobs, so it is never a proof itself.
3. Each job has one record of its environment, and each value of it is equal to the value that a new job on this system would get now.

The other jobs do not run only if all three systems give the same run. `Copperline required checks` compares the three values again. Without the proof, each job must be a `success`. With the proof, each job must be `skipped`.

There is no cache and no stored mark. A cache entry is a statement of the job that wrote it, and a commit could write a false one and then remove its change. Here, a commit with another workflow or script always does a complete run.

## Risks

- **Inputs without a version.** The processor of the runner, the time and the servers of GitHub, KiCad and npm are different in each run. The timing checks, the random seeds and the fuzz runs give a new sample in a complete run, and no new sample with a reuse. A result is not used after three days, and `main` and the integration branches always do a complete run.
- **An intermittent fault.** A second run with equal inputs can find a fault that the first one did not. The reuse removes this chance.
- **Evidence.** The artifacts of the checks are in the earlier run and name its commit. The two commits have the same inputs, but not the same hash. GitHub deletes the artifacts after its usual time.
- **The repository checks itself.** A commit can change `reuse.mjs` or the workflow so that a check does not run. This was also true before. `unit_workflow_policy` compares the complete text of the job, its conditions and the last job, but a review must look at each change of these files.
- **New tools.** If a job gets a tool from a new source, add its version to `environmentKey`. For Ubuntu, a package that is not in the list gives an unknown environment. For another source, only a review finds this.

- **The compiler cache of the MSVC jobs.** It comes from an earlier run, also of another commit, and the decision does not compare it. Its key has the content of all inputs of the compiler, and `ccache-test.ps1` proves this. But a commit can change the scripts, write a wrong object with a correct key, and then remove its change. A later run of the same branch can then use this object, and a reuse can use the result of that run. Two rules limit this. GitHub gives a cache only to the same branch, to its pull requests and, if it is from `main`, to all branches. `main` never uses the cache, so its run after the merge compiles all files.

## Remove it

Revert the commit that added this file. No other change needs it.
