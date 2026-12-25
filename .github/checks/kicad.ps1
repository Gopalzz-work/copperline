$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$installer = "$env:RUNNER_TEMP\kicad.exe"
# 929 MB needed 5 seconds in run 51660951512. Less than 3 MB/s for 30 seconds, or
# 300 seconds, ends a try, so a slow server cannot use the time of the tests.
curl.exe -fL --retry 2 --retry-delay 5 --connect-timeout 30 --speed-limit 3000000 --speed-time 30 --max-time 300 -o $installer https://github.com/KiCad/kicad-source-mirror/releases/download/10.0.9/kicad-10.0.9-x86_64.exe
if ((Get-FileHash $installer -Algorithm SHA256).Hash -ne '57FBBDDD41A2A5B9D12D7C650BB159033D508396088582BE2E79AC9C1286130A') {
  throw 'KiCad checksum mismatch'
}
$install = Start-Process $installer -ArgumentList '/S','/allusers' -Wait -PassThru
if ($install.ExitCode -ne 0) { throw 'KiCad install failed' }
$env:PATH += ';C:\msys64\ucrt64\bin'
# The pinned prototype names the one release that it accepts. Give it the release
# that is installed above, only in this disposable checkout.
$adapter = '.ci-fixture/prototype/kicad.mjs'
$pinned = "versions: Object.freeze(['10.0.8'])"
$text = Get-Content $adapter -Raw
if (-not $text.Contains($pinned)) { throw 'The prototype does not have the expected KiCad release' }
Set-Content $adapter $text.Replace($pinned, $pinned.Replace('10.0.8', '10.0.9')) -NoNewline
bun install --cwd .ci-fixture/prototype --frozen-lockfile --ignore-scripts
pwsh -NoProfile -File "$PSScriptRoot/kicad-trial-test.ps1" -Build native
