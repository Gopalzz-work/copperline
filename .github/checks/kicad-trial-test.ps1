# Run in a separate PowerShell process so test settings never reach the installer.
param([Parameter(Mandatory)] [string] $Build)
$ErrorActionPreference = 'Stop'

function Assert-Profile($Expected) {
  if ($env:KICAD_CLI -cne $Expected -or $env:KICAD_SHARE -cne $Expected -or
      $env:KICAD_CONFIG_HOME -cne $Expected) {
    throw 'KiCad trial changed the calling environment'
  }
}

foreach ($existing in $false, $true) {
  $dir = $Build
  $before = $null
  if ($existing) {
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
}
