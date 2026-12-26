# Regression property for GitHub Actions pwsh exit propagation.
# Actions dot-sources a wrapper that exits with LASTEXITCODE after the script.
# An expected negative native process must not leak exit 1 on success, while
# genuine script failures must still fail the step.
$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path "$PSScriptRoot\..\..").Path
$tmpRoot = Join-Path ($env:RUNNER_TEMP ?? [IO.Path]::GetTempPath()) ("copperline-r3-wrapper-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $tmpRoot -Force | Out-Null

function Fail([string]$Message) {
  throw "PowerShell wrapper property failed: $Message"
}

function Quote-PowerShell([string]$Value) {
  return $Value.Replace("'", "''")
}

$pwsh = (Get-Process -Id $PID).Path
$pwshQuoted = Quote-PowerShell $pwsh
$PSNativeCommandUseErrorActionPreference = $false

function New-WrapperFile([string]$Name, [string]$ScriptPath) {
  $wrapperPath = Join-Path $tmpRoot $Name
  $quotedScript = Quote-PowerShell $ScriptPath
  $lines = @(
    "`$ErrorActionPreference = 'stop'",
    "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8",
    "`$global:LASTEXITCODE = 0",
    "& '$quotedScript'",
    "if ((Test-Path -LiteralPath variable:\LASTEXITCODE)) { exit `$LASTEXITCODE }"
  )
  Set-Content -LiteralPath $wrapperPath -Value $lines -Encoding utf8
  return $wrapperPath
}

function Invoke-ActionsWrapper([string]$WrapperPath) {
  $quotedWrapper = Quote-PowerShell $WrapperPath
  Push-Location $repoRoot
  try {
    $raw = & $pwsh -NoProfile -Command ". '$quotedWrapper'" 2>&1
    $exitCode = $LASTEXITCODE
    $output = ($raw | Out-String)
  } finally {
    Pop-Location
  }
  return [pscustomobject]@{ ExitCode = $exitCode; Output = $output }
}

function New-NativeCheckScript([string]$Name, [bool]$ResetLastExit, [string]$Marker) {
  $path = Join-Path $tmpRoot $Name
  $lines = @(
    '$ErrorActionPreference = "Stop"',
    '$PSNativeCommandUseErrorActionPreference = $false',
    "& '$pwshQuoted' -NoProfile -Command `"exit 1`"",
    '$exitCode = $LASTEXITCODE',
    'if ($exitCode -ne 1) { throw "expected exit 1, got $exitCode" }'
  )
  if ($ResetLastExit) {
    $lines += '$global:LASTEXITCODE = 0'
    $lines += "Write-Host `"PASS $Marker`""
  } else {
    $lines += "Write-Host `"PASS $Marker`""
  }
  Set-Content -LiteralPath $path -Value $lines -Encoding utf8
  return $path
}

try {
  $resetScript = New-NativeCheckScript "negative-reset.ps1" $true "expected negative reset"
  $resetResult = Invoke-ActionsWrapper (New-WrapperFile "wrapper-negative-reset.ps1" $resetScript)
  if ($resetResult.ExitCode -ne 0) {
    Fail "expected-negative reset returned $($resetResult.ExitCode): $($resetResult.Output)"
  }
  if (-not $resetResult.Output.Contains("PASS expected negative reset")) {
    Fail "expected-negative reset marker missing: $($resetResult.Output)"
  }
  Write-Host "PASS wrapper accepted expected negative native process"

  $unresetScript = New-NativeCheckScript "negative-unreset.ps1" $false "expected negative unreset"
  $unresetResult = Invoke-ActionsWrapper (New-WrapperFile "wrapper-negative-unreset.ps1" $unresetScript)
  if ($unresetResult.ExitCode -eq 0) {
    Fail "unreset expected-negative script did not leak LASTEXITCODE: $($unresetResult.Output)"
  }
  if (-not $unresetResult.Output.Contains("PASS expected negative unreset")) {
    Fail "expected-negative unreset marker missing: $($unresetResult.Output)"
  }
  Write-Host "PASS wrapper reproduced leaked LASTEXITCODE from expected negative process"

  $throwScript = Join-Path $tmpRoot "throw.ps1"
  Set-Content -LiteralPath $throwScript -Encoding ascii -Value @(
    '$ErrorActionPreference = "Stop"',
    'throw "injected wrapper failure"'
  )
  $throwResult = Invoke-ActionsWrapper (New-WrapperFile "wrapper-throw.ps1" $throwScript)
  if ($throwResult.ExitCode -eq 0) {
    Fail "wrapper accepted a throwing script: $($throwResult.Output)"
  }
  if (-not $throwResult.Output.Contains("injected wrapper failure")) {
    Fail "wrapper hid the real failure message: $($throwResult.Output)"
  }
  Write-Host "PASS wrapper propagated real script failure"

  $guardTest = Join-Path $repoRoot ".github\checks\revision-guard-test.ps1"
  $guardResult = Invoke-ActionsWrapper (New-WrapperFile "wrapper-real-guard.ps1" $guardTest)
  if ($guardResult.ExitCode -ne 0) {
    Fail "revision-guard-test.ps1 under Actions wrapper returned $($guardResult.ExitCode): $($guardResult.Output)"
  }
  if (-not $guardResult.Output.Contains("PASS revision guard properties")) {
    Fail "revision-guard-test.ps1 success marker missing: $($guardResult.Output)"
  }
  Write-Host "PASS revision-guard-test.ps1 returns 0 under Actions wrapper"

  $global:LASTEXITCODE = 0
  Write-Host "PASS PowerShell Actions wrapper exit properties: $tmpRoot"
} finally {
  if (Test-Path -LiteralPath $tmpRoot) {
    Remove-Item -LiteralPath $tmpRoot -Recurse -Force -ErrorAction SilentlyContinue
  }
}
