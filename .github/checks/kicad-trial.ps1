# Run with the installed 10.0.9 distribution, without a GUI or a user profile.
param([Parameter(Mandatory)] [string] $Build)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$root = Join-Path $env:ProgramFiles 'KiCad\10.0'
$previousCli = $env:KICAD_CLI
$previousShare = $env:KICAD_SHARE
$previousHome = $env:KICAD_CONFIG_HOME
try {
  $env:KICAD_CLI = Join-Path $root 'bin\kicad-cli.exe'
  $env:KICAD_SHARE = Join-Path $root 'share\kicad'
  $env:KICAD_CONFIG_HOME = (New-Item -ItemType Directory -Path "$Build\kicad-config").FullName
  $profileDir = New-Item -ItemType Directory -Path "$env:KICAD_CONFIG_HOME\10.0"
  foreach ($table in 'sym-lib-table', 'fp-lib-table') {
    $source = Join-Path $env:KICAD_SHARE "template\$table"
    if ((Get-Item -LiteralPath $source).Length -eq 0) { throw "Empty KiCad table: $table" }
    Copy-Item -LiteralPath $source -Destination $profileDir.FullName
  }
  bun --no-install .ci-fixture/prototype/kicad.mjs
  bun --no-install .github/checks/panel-properties.mjs $Build
  bun --no-install .ci-fixture/prototype/dual-trial.mjs "$Build/importer.exe" "$Build/dual"
  if ((Get-Content "$Build/dual/toolchain.json" -Raw | ConvertFrom-Json).version -ne '10.0.9') {
    throw 'Unexpected KiCad release'
  }
  if ((Get-Content "$Build/dual/warnings.json" -Raw | ConvertFrom-Json -NoEnumerate).Count -ne 0) {
    throw 'Builder warnings'
  }
} finally {
  $env:KICAD_CLI = $previousCli
  $env:KICAD_SHARE = $previousShare
  $env:KICAD_CONFIG_HOME = $previousHome
}
