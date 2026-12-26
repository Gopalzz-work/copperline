# Failure proofs for the clean-revision guard on Windows runners.
# Builds a disposable repository, exercises dirty/staged/untracked/mismatch
# rejection and proves msvc-engine.ps1 rejects dirty input before building.
$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path "$PSScriptRoot\..\..").Path
$tmpRoot = Join-Path ($env:RUNNER_TEMP ?? [IO.Path]::GetTempPath()) ("copperline-r2-guard-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $tmpRoot -Force | Out-Null

function Fail([string]$Message) {
  throw "revision guard property failed: $Message"
}

function Invoke-Git {
  param([string]$Root, [string[]]$GitArgs)
  $output = & git -C $Root @GitArgs 2>&1
  if ($LASTEXITCODE -ne 0) {
    throw "git $($GitArgs -join ' ') failed: $output"
  }
  return $output
}

function New-RepoCopy([string]$Source, [string]$Destination) {
  # Copy-Item copied one file after the other, and each copy needed 9 seconds.
  robocopy.exe $Source $Destination /E /MT:16 /NFL /NDL /NJH /NJS /NP | Out-Null
  if ($LASTEXITCODE -ne 1) { Fail "cannot copy the fixture: robocopy gave $LASTEXITCODE" }
  $global:LASTEXITCODE = 0
  return $Destination
}

function Expect-GuardThrow {
  param([string]$Label, [string]$Root, [string]$Needle)
  $threw = $false
  $message = ""
  try {
    Assert-CleanRevision -RepoRoot $Root | Out-Null
  } catch {
    $threw = $true
    $message = $_.Exception.Message
  }
  if (-not $threw) { Fail "$Label was accepted" }
  if (-not $message.Contains($Needle)) {
    Fail "$Label missing '$Needle': $message"
  }
  Write-Host "PASS revision guard rejected $Label"
}

try {
  $base = Join-Path $tmpRoot "base"
  New-Item -ItemType Directory -Path $base -Force | Out-Null
  # "S" is a file that reuse.mjs removed, because it is no input.
  $files = & git -C $repoRoot ls-files -t --cached --others --exclude-standard
  if ($LASTEXITCODE -ne 0) { Fail "cannot list repository files" }
  $files = $files | Where-Object { $_ -and -not $_.StartsWith("S ") } | ForEach-Object { $_.Substring(2) }
  # One command for each file needed 30 seconds.
  $list = Join-Path $tmpRoot "files.txt"
  $archive = Join-Path $tmpRoot "files.tar"
  $files | Where-Object {
    $_ -and -not (Test-Path -LiteralPath (Join-Path $repoRoot $_) -PathType Container)
  } | Set-Content -LiteralPath $list -Encoding utf8NoBOM
  $tar = "$env:SystemRoot\System32\tar.exe"
  & $tar -c -f $archive -C $repoRoot -T $list
  if ($LASTEXITCODE -ne 0) { Fail "cannot copy the repository files" }
  & $tar -x -f $archive -C $base
  if ($LASTEXITCODE -ne 0) { Fail "cannot write the fixture files" }
  $copied = @(Get-ChildItem -LiteralPath $base -Recurse -File -Force).Count
  $wanted = @(Get-Content -LiteralPath $list).Count
  if ($copied -ne $wanted -or $wanted -eq 0) { Fail "the fixture has $copied of $wanted files" }
  Invoke-Git -Root $base -GitArgs @("init", "-q") | Out-Null
  Invoke-Git -Root $base -GitArgs @("add", "-A") | Out-Null
  Invoke-Git -Root $base -GitArgs @(
    "-c", "user.name=Copperline Property",
    "-c", "user.email=copperline-property@example.invalid",
    "-c", "commit.gpgsign=false",
    "commit", "-qm", "revision guard fixture"
  ) | Out-Null
  $revision = (Invoke-Git -Root $base -GitArgs @("rev-parse", "HEAD") | Out-String).Trim()
  $tree = (Invoke-Git -Root $base -GitArgs @("rev-parse", "HEAD^{tree}") | Out-String).Trim()
  if (-not $revision -or -not $tree) { Fail "fixture revision or tree is empty" }

  . (Join-Path $base ".github\checks\revision-guard.ps1")
  $info = Assert-CleanRevision -RepoRoot $base
  if ($info.Revision -ne $revision -or $info.Tree -ne $tree -or $info.Worktree -ne "clean") {
    Fail "clean guard returned unexpected metadata"
  }
  Write-Host "PASS revision guard clean control: revision=$revision tree=$tree"

  try {
    Assert-CleanRevision -RepoRoot $base -ExpectedRevision ("0" * 40) | Out-Null
    Fail "revision mismatch was accepted"
  } catch {
    if (-not $_.Exception.Message.Contains("not candidate revision")) { throw }
    Write-Host "PASS revision guard mismatch rejected"
  }

  $dirtyTracked = New-RepoCopy $base (Join-Path $tmpRoot "dirty-tracked")
  Add-Content -LiteralPath (Join-Path $dirtyTracked "LICENSE") -Value "# dirty tracked edit"
  Expect-GuardThrow -Label "tracked modification" -Root $dirtyTracked -Needle "dirty working tree"

  $dirtyStaged = New-RepoCopy $base (Join-Path $tmpRoot "dirty-staged")
  Add-Content -LiteralPath (Join-Path $dirtyStaged "LICENSE") -Value "# staged edit"
  Invoke-Git -Root $dirtyStaged -GitArgs @("add", "LICENSE") | Out-Null
  Expect-GuardThrow -Label "staged modification" -Root $dirtyStaged -Needle "dirty working tree"

  $dirtyUntracked = New-RepoCopy $base (Join-Path $tmpRoot "dirty-untracked")
  Set-Content -LiteralPath (Join-Path $dirtyUntracked "untracked-input.txt") -Value "untracked input"
  Expect-GuardThrow -Label "untracked input" -Root $dirtyUntracked -Needle "dirty working tree"

  $cleanOutputs = New-RepoCopy $base (Join-Path $tmpRoot "clean-outputs")
  New-Item -ItemType Directory -Path (Join-Path $cleanOutputs "evidence") -Force | Out-Null
  New-Item -ItemType Directory -Path (Join-Path $cleanOutputs "build") -Force | Out-Null
  Set-Content -LiteralPath (Join-Path $cleanOutputs "evidence\run.log") -Value "log"
  Set-Content -LiteralPath (Join-Path $cleanOutputs "build\output.bin") -Value "obj"
  $ignoredInfo = Assert-CleanRevision -RepoRoot $cleanOutputs
  if ($ignoredInfo.Worktree -ne "clean") { Fail "ignored outputs control failed" }
  Write-Host "PASS revision guard accepted ignored outputs"

  $dirtyEngine = New-RepoCopy $base (Join-Path $tmpRoot "dirty-engine")
  Add-Content -LiteralPath (Join-Path $dirtyEngine "LICENSE") -Value "# dirty engine input"
  $script = Join-Path $dirtyEngine ".github\checks\msvc-engine.ps1"
  $pwsh = (Get-Process -Id $PID).Path
  $PSNativeCommandUseErrorActionPreference = $false
  $output = & $pwsh -NoProfile -File $script -Mode Release 2>&1 | Out-String
  $exitCode = $LASTEXITCODE
  if ($exitCode -eq 0) { Fail "msvc-engine.ps1 accepted a dirty worktree" }
  if (-not $output.Contains("dirty working tree")) {
    Fail "msvc-engine.ps1 dirty rejection message missing: $output"
  }
  if (Test-Path -LiteralPath (Join-Path $dirtyEngine "evidence\matrix\check-Release.json")) {
    Fail "msvc-engine.ps1 wrote result evidence on dirty input"
  }
  # The Actions pwsh wrapper exits with LASTEXITCODE after this script. Clear
  # the expected negative child status so a passing proof returns 0; real
  # failures above throw and still propagate.
  $global:LASTEXITCODE = 0
  Write-Host "PASS dirty runner rejected: msvc-engine"
  Write-Host "PASS revision guard properties: $tmpRoot"
} finally {
  if (Test-Path -LiteralPath $tmpRoot) {
    Remove-Item -LiteralPath $tmpRoot -Recurse -Force -ErrorAction SilentlyContinue
  }
}
