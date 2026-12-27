# Run in a separate PowerShell process so test settings never reach the installer.
# Without -Settings, the trials with and without settings of the caller run at the same
# time, each in its own process and its own directory. One after the other, they needed
# 2 x 67 seconds (run 51890938850).
param(
  [Parameter(Mandatory)] [string] $Build,
  [ValidateSet('unset', 'set')] [string] $Settings
)
$ErrorActionPreference = 'Stop'

function Assert-Profile($Expected) {
  if ($env:KICAD_CLI -cne $Expected -or $env:KICAD_SHARE -cne $Expected -or
      $env:KICAD_CONFIG_HOME -cne $Expected) {
    throw 'KiCad trial changed the calling environment'
  }
}

if (-not $Settings) {
  $pwsh = (Get-Process -Id $PID).Path
  $trials = foreach ($name in 'unset', 'set') {
    $out = "$Build\trial-$name.txt"
    $process = Start-Process $pwsh -PassThru -NoNewWindow -RedirectStandardOutput $out `
      -RedirectStandardError "$out.err" `
      -ArgumentList '-NoProfile', '-File', "`"$PSCommandPath`"", '-Build', "`"$Build`"", '-Settings', $name
    # Without this, PowerShell does not keep the exit code.
    $null = $process.Handle
    [pscustomobject]@{ Name = $name; Process = $process; Out = $out }
  }
  $failed = @()
  foreach ($trial in $trials) {
    $trial.Process.WaitForExit()
    Get-Content -LiteralPath $trial.Out, "$($trial.Out).err"
    $done = Select-String -LiteralPath $trial.Out -SimpleMatch "PASS KiCad trial, settings $($trial.Name)" -Quiet
    if ($trial.Process.ExitCode -ne 0 -or -not $done) {
      $failed += "$($trial.Name) (exit code $($trial.Process.ExitCode))"
    }
  }
  if ($failed) { throw "KiCad trial failed, settings: $($failed -join ', ')" }
  return
}

$dir = $Build
$before = $null
if ($Settings -eq 'set') {
  $dir = (New-Item -ItemType Directory -Path "$Build\with-settings").FullName
  Copy-Item "$Build\importer.exe" $dir
  $before = 'unused-test-setting'
}
$env:KICAD_CONFIG_HOME = $before
$env:KICAD_SHARE = $before
$env:KICAD_CLI = $before
& "$PSScriptRoot/kicad-trial.ps1" -Build $dir
Assert-Profile $before
# Reusing a profile must fail without replacing the caller's settings.
try {
  & "$PSScriptRoot/kicad-trial.ps1" -Build $dir
  throw 'KiCad trial reused an existing profile'
} catch [System.IO.IOException] {
  if ($_.CategoryInfo.Category -ne 'ResourceExists') { throw }
}
Assert-Profile $before
Write-Host "PASS KiCad trial, settings $Settings"
