$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$installer = "$env:RUNNER_TEMP\kicad.exe"
curl.exe -fL --retry 3 -o $installer https://github.com/KiCad/kicad-source-mirror/releases/download/10.0.8/kicad-10.0.8-x86_64.exe
if ((Get-FileHash $installer -Algorithm SHA256).Hash -ne '5652B9ED52FCA4AA63EC2EC61C8BFD4FAB4F6A2FBFDB441DEF2972B0E9B2DFC7') {
  throw 'KiCad checksum mismatch'
}
$install = Start-Process $installer -ArgumentList '/S','/allusers' -Wait -PassThru
if ($install.ExitCode -ne 0) { throw 'KiCad install failed' }
$env:PATH += ';C:\msys64\ucrt64\bin'
bun install --cwd .ci-fixture/prototype --frozen-lockfile --ignore-scripts
pwsh -NoProfile -File "$PSScriptRoot/kicad-trial-test.ps1" -Build native
