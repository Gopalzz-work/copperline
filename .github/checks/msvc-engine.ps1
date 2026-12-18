# Build and test the owned engine with MSVC on a hosted Windows runner.
param(
  [ValidateSet("Debug", "Release")] [string] $Mode = "Release"
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$repoRoot = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $repoRoot
New-Item -ItemType Directory -Path "evidence\matrix" -Force | Out-Null
$logPath = Join-Path $repoRoot "evidence\matrix\engine-$Mode.log"
Set-Content -Path $logPath -Value "engine-matrix Windows mode=$Mode" -Encoding ascii

$revision = (git rev-parse HEAD).Trim()
$expected = if ($env:CANDIDATE_REVISION) { $env:CANDIDATE_REVISION } else { $revision }
if ($revision -ne $expected) {
  throw "Checked-out revision $revision is not candidate revision $expected"
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"

function Invoke-Logged([string]$Label, [scriptblock]$Action) {
  Add-Content -Path $logPath -Value "== $Label"
  & $Action *>&1 | Tee-Object -FilePath $logPath -Append
  if ($LASTEXITCODE -ne 0) {
    throw "$Label failed with exit code $LASTEXITCODE"
  }
}

$build = "build/engine-$Mode"
if (Test-Path $build) { Remove-Item -Recurse -Force $build }
$junitPath = Join-Path $repoRoot "evidence\matrix\junit-$Mode.xml"
if (Test-Path $junitPath) { Remove-Item -Force $junitPath }
$resultPath = Join-Path $repoRoot "evidence\matrix\check-$Mode.json"

Add-Content -Path $logPath -Value "revision=$revision"
Invoke-Logged "configure" {
  cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$Mode" `
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
}
Invoke-Logged "build" { cmake --build $build }
Invoke-Logged "ctest" {
  ctest --test-dir $build --no-tests=error --output-on-failure --output-junit $junitPath
}
Invoke-Logged "mandatory-cases" {
  cmake "-DJUNIT=$junitPath" -DPLATFORM=windows -DSYNTHETIC_ONLY=ON `
    "-DRESULT=$resultPath" -P .github/checks/check-junit.cmake
}
$meta = [ordered]@{
  schema = "copperline.engine-matrix.v1"
  revision = $revision
  mode = $Mode
  platform = "windows"
  compiler = "msvc"
}
$meta | ConvertTo-Json -Compress | Set-Content -Path (Join-Path $repoRoot "evidence\matrix\meta-$Mode.json") -Encoding ascii
