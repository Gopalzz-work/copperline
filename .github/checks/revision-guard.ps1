# Reject dirty working trees and revision mismatches before an evidence runner
# records results. Returns the revision, tree hash and clean worktree state.
function Assert-CleanRevision {
  param(
    [Parameter(Mandatory = $true)] [string] $RepoRoot,
    [string] $ExpectedRevision = "",
    [string] $LogPath = ""
  )
  if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw "revision guard: git is required to bind evidence to a revision"
  }
  Push-Location -LiteralPath $RepoRoot
  try {
    $revision = (& git rev-parse --verify "HEAD^{commit}" 2>$null | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $revision) {
      throw "revision guard: cannot resolve HEAD commit"
    }
    $tree = (& git rev-parse --verify "HEAD^{tree}" 2>$null | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $tree) {
      throw "revision guard: cannot resolve HEAD tree"
    }
    $statusLines = @(& git status --porcelain=v1 --untracked-files=normal 2>$null)
    if ($LASTEXITCODE -ne 0) {
      throw "revision guard: git status failed"
    }
    $dirty = @($statusLines | Where-Object {
      $_ -and ($_.ToString().Trim().Length -gt 0)
    })
    if ($dirty.Count -gt 0) {
      $message = "revision guard: dirty working tree cannot be attributed to $revision"
      if ($LogPath) {
        Add-Content -LiteralPath $LogPath -Value $message
      }
      $detail = @($dirty | Select-Object -First 20)
      throw ($message + [Environment]::NewLine + ($detail -join [Environment]::NewLine))
    }
    if ($ExpectedRevision -and $revision -ne $ExpectedRevision) {
      $message = "revision guard: checked-out revision $revision is not candidate revision $ExpectedRevision"
      if ($LogPath) {
        Add-Content -LiteralPath $LogPath -Value $message
      }
      throw $message
    }
    $meta = @("revision=$revision", "tree=$tree", "worktree=clean")
    if ($LogPath) {
      Add-Content -LiteralPath $LogPath -Value $meta
    }
    return [pscustomobject]@{
      Revision = $revision
      Tree = $tree
      Worktree = "clean"
    }
  } finally {
    Pop-Location
  }
}
