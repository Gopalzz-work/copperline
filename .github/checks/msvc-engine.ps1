# Build and test the owned engine with MSVC on a hosted Windows runner.
# Usage: msvc-engine.ps1 -Mode Debug|Release [-Part <k>/<n>]
# Without a part, all tests run. The hosted jobs run one part each, see
# test-parts.cmake. Each part builds all programs.
# If COPPERLINE_CCACHE_DIR is set, ccache.ps1 keeps the objects of the compiler there.
param(
  [ValidateSet("Debug", "Release")] [string] $Mode = "Release",
  [ValidatePattern("^[1-9][0-9]?/[1-9][0-9]?$")] [string] $Part = "1/1"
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

# The tests and the compiler write their temporary files here.
if ($env:RUNNER_TEMP) {
  Invoke-Logged "temporary directory" { & "$PSScriptRoot\private-temp.ps1" -Parent $env:RUNNER_TEMP; $global:LASTEXITCODE = 0 }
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
$options = @()
$ccache = ""
if ($env:COPPERLINE_CCACHE_DIR) {
  $ccache = & "$PSScriptRoot\ccache.ps1" -Directory $env:COPPERLINE_CCACHE_DIR -Root $repoRoot
  # The debug data must be in the object (/Z7), because ccache does not keep a
  # program database.
  $options = @("-DCMAKE_C_COMPILER_LAUNCHER=$ccache", "-DCMAKE_POLICY_DEFAULT_CMP0141=NEW")
  if ($Mode -eq "Debug") { $options += "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded" }
}
Invoke-Logged "configure" {
  cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$Mode" `
    "-DCMAKE_MSVC_RUNTIME_LIBRARY=$runtime" `
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCOPPERLINE_REAL_OMC_TESTS=OFF `
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON @options
}
# One run shows the errors of all files. An error still fails the step.
Invoke-Logged "build" { cmake --build $build -- -k 0 }
if ($ccache) { Invoke-Logged "ccache" { & $ccache --show-stats } }
$selection = @()
$check = @()
$kind = "msvc-$Mode"
# ctest starts the longest test first.
Invoke-Logged "times" {
  cmake "-DCOSTS=$build/Testing/Temporary/CTestCostData.txt" "-DKIND=$kind" -P .github/checks/test-parts.cmake
}
if ($Part -ne "1/1") {
  $testList = Join-Path $repoRoot "evidence\matrix\all-tests-$Mode.txt"
  ctest --test-dir $build --show-only | Set-Content -Path $testList -Encoding ascii
  if ($LASTEXITCODE -ne 0) { throw "ctest cannot list the tests" }
  $expression = cmake "-DTESTS=$testList" "-DPART=$Part" "-DKIND=$kind" -P .github/checks/test-parts.cmake
  if ($LASTEXITCODE -ne 0 -or -not $expression) { throw "Part $Part has no tests" }
  $selection = @("--tests-regex", $expression)
  $check = @("-DTESTS=$testList", "-DPART=$Part", "-DKIND=$kind")
}
# The runner has four processors, and its virus scanner does not scan the files. Ten
# tests needed 94 seconds with TEMP on C: and three at a time, 71 seconds on D:, and 61
# on D: with four at a time. Six at a time needed 64 (run 51909157854).
Invoke-Logged "ctest" {
  ctest --test-dir $build --parallel 4 --no-tests=error --output-on-failure --output-junit $junitPath @selection
}
Invoke-Logged "mandatory-cases" {
  cmake "-DJUNIT=$junitPath" -DPLATFORM=windows -DSYNTHETIC_ONLY=ON @check `
    "-DRESULT=$resultPath" -P .github/checks/check-junit.cmake
}
if ($Mode -eq "Release" -and $Part.StartsWith("1/")) {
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
  part = $Part
  platform = "windows"
  compiler = "msvc"
}
$meta | ConvertTo-Json -Compress | Set-Content -Path (Join-Path $repoRoot "evidence\matrix\meta-$Mode.json") -Encoding ascii
