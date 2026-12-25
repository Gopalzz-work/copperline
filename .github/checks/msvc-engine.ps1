# Build and test the owned engine with MSVC on a hosted Windows runner.
param(
  [ValidateSet("Debug", "Release")] [string] $Mode = "Release"
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$repoRoot = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $repoRoot
. "$PSScriptRoot\revision-guard.ps1"
New-Item -ItemType Directory -Path "evidence\matrix" -Force | Out-Null
$logPath = Join-Path $repoRoot "evidence\matrix\engine-$Mode.log"
Set-Content -Path $logPath -Value "engine-matrix Windows mode=$Mode" -Encoding ascii

$expected = if ($env:CANDIDATE_REVISION) { $env:CANDIDATE_REVISION } else { "" }
try {
  $guard = Assert-CleanRevision -RepoRoot $repoRoot -ExpectedRevision $expected -LogPath $logPath
} catch {
  Add-Content -LiteralPath $logPath -Value $_.Exception.Message
  throw
}
$revision = $guard.Revision
$tree = $guard.Tree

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
Add-Content -Path $logPath -Value "tree=$tree"
# The Release program is the one that a person gets. It contains the C runtime, so
# it needs no other installation.
$runtime = if ($Mode -eq "Release") { "MultiThreaded" } else { "MultiThreadedDebugDLL" }
Invoke-Logged "configure" {
  cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$Mode" `
    "-DCMAKE_MSVC_RUNTIME_LIBRARY=$runtime" `
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCOPPERLINE_REAL_OMC_TESTS=OFF `
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
}
# One run shows the errors of all files. An error still fails the step.
Invoke-Logged "build" { cmake --build $build -- -k 0 }
# The runner has four processors. Three tests at a time leave one for the virus
# scanner and the programs that a test starts. One after the other, the tests needed
# 1307 seconds (run 51660951512). With three
# at a time, they needed 686 seconds, and the slowest one, unit_cmake_config, 157 of
# its 360 seconds (run 51683569045).
Invoke-Logged "ctest" {
  ctest --test-dir $build --parallel 3 --no-tests=error --output-on-failure --output-junit $junitPath
}
Invoke-Logged "mandatory-cases" {
  cmake "-DJUNIT=$junitPath" -DPLATFORM=windows -DSYNTHETIC_ONLY=ON `
    "-DRESULT=$resultPath" -P .github/checks/check-junit.cmake
}
if ($Mode -eq "Release") {
  $program = Join-Path $repoRoot "evidence\matrix\copperline.exe"
  Copy-Item -LiteralPath "$build\copperline.exe" -Destination $program
  $hash = (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
  Set-Content -LiteralPath "$program.sha256" -Value "$hash  copperline.exe" -Encoding ascii
}
$meta = [ordered]@{
  schema = "copperline.engine-matrix.v1"
  revision = $revision
  tree = $tree
  worktree = "clean"
  mode = $Mode
  platform = "windows"
  compiler = "msvc"
}
$meta | ConvertTo-Json -Compress | Set-Content -Path (Join-Path $repoRoot "evidence\matrix\meta-$Mode.json") -Encoding ascii
