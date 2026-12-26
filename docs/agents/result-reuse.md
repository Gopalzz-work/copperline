# Reuse of a result

Workflow: [verify.yml](../../.github/workflows/verify.yml). Program: [reuse.mjs](../../.github/checks/reuse.mjs). Test: [reuse-test.mjs](../../.github/checks/reuse-test.mjs).

A change of documents only does not change the result of a check. If each input of a run is equal to the inputs of an earlier complete run, the jobs do not run again, and `Copperline required checks` names the earlier run. Each value that is not known gives a complete run.

## When a complete run is necessary

- Always on `main`, on `integration*` and `release*` branches, for a tag, for a merge group and for each second attempt. So "Re-run all jobs" is the way to get a complete run by hand.
- If one input is different or not known, or if GitHub does not answer.
- If the three systems do not find the same earlier run.

## The inputs

| Input | How it is compared |
| --- | --- |
| Source, tests, test data, thresholds, scripts, workflow, versions of actions, Bun, npm packages and KiCad | The Git tree: the mode, the type, the hash and the path of each file. Only the files in [not-inputs.txt](../../.github/checks/not-inputs.txt) are left out. |
| Files that are no input | Each job removes them from its checkout before it starts. A check that reads one of them fails, also in the first complete run. A new file is an input until the list names it. |
| The names of all files, also of those that are no input | A check that lists a directory does not fail if a file is absent. It only finds fewer files. Two such checks are known for these directories. `unit_script_policy` refuses two names that differ only in capital letters. `git status`, in `revision-guard` and in `reuse.mjs`, shows a lost file if two names are one name on Windows or macOS. So `reuse.mjs` compares all names of the commit itself, in each job and before the decision. It compares the name of each file and of each directory, and it ignores capital letters and the Unicode form of a letter. Two such names stop each job, and no result is used. `reuse-test.mjs` finds a new CMake list of these directories. For another program that makes such a list, only a review finds it. |
| The merge commit and the base of a pull request | `portable` uses the merge commit, and `performance` compares with the base. Their inputs must also be equal. |
| Runner image, with its compilers, CMake, Node.js, Xcode and Visual Studio | `ImageOS` and `ImageVersion` |
| Ubuntu packages | The version and the SHA256 of each package that the jobs can install, with all dependencies. A job also compares each package that it installed with this list. |
| OpenModelica | The package list of its server, and the version and the SHA256 of each Ubuntu package that `omc` needs |
| Homebrew | The versions of `jq`, `ninja` and `ccache`, and of all that they need. A job without `ccache` does not record it. |
| MSYS2 | The versions of all packages. A job that did not change the MSYS2 packages of the image does not record them. |

At its end, each job writes these values in the name of a step: `Environment image=... apt=...`. GitHub keeps this name with the result of the job, and a job of another run cannot change it.

## The decision

The job `reuse` runs on each of the three systems. It asks GitHub for the successful runs of this workflow in this repository in the last three days, from `push` and `workflow_dispatch` only. It accepts a run if all of these are true:

1. The files at its commit give the same key. Git calculates this. The run does not state it.
2. Each job of the run has the result `success`. A run that used an earlier result has skipped jobs, so it is never a proof itself.
3. Each job has one record of its environment, and each value of it is equal to the value that a new job on this system would get now.

The other jobs do not run only if all three systems give the same run. `Copperline required checks` compares the three values again. Without the proof, each job must be a `success`. With the proof, each job must be `skipped`.

There is no cache and no stored mark. A cache entry is a statement of the job that wrote it, and a commit could write a false one and then remove its change. Here, a commit with another workflow or script has another key.

## Risks

- **Inputs without a version.** The processor of the runner, the time and the servers of GitHub, KiCad and npm are different in each run. The timing checks, the random seeds and the fuzz runs give a new sample in a complete run, and no new sample with a reuse. A result is not used after three days, and `main` and the integration branches always do a complete run.
- **An intermittent fault.** A second run with equal inputs can find a fault that the first one did not. The reuse removes this chance.
- **Evidence.** The artifacts of the checks are in the earlier run and name its commit. The two commits have the same inputs, but not the same hash. GitHub deletes the artifacts after its usual time.
- **The repository checks itself.** A commit can change `reuse.mjs` or the workflow so that a check does not run. This was also true before. `unit_workflow_policy` compares the complete text of the job, its conditions and the last job, but a review must look at each change of these files.
- **New tools.** If a job gets a tool from a new source, add its version to `environmentKey`. For Ubuntu, a package that is not in the list gives an unknown environment. For another source, only a review finds this.

- **The compiler cache of the MSVC jobs.** It comes from an earlier run, also of another commit, and the decision does not compare it. Its key has the content of all inputs of the compiler, and `ccache-test.ps1` proves this. But a commit can change the scripts, write a wrong object with a correct key, and then remove its change. A later run of the same branch can then use this object, and a reuse can use the result of that run. Two rules limit this. GitHub gives a cache only to the same branch, to its pull requests and, if it is from `main`, to all branches. `main` never uses the cache, so its run after the merge compiles all files.

## Remove it

Revert the commit that added this file. No other change needs it.
