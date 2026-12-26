# TEMPORARY: measure the computer and the test settings. Remove after the measurement.
$ErrorActionPreference = "Continue"
$PSNativeCommandUseErrorActionPreference = $false
Get-MpComputerStatus | Select-Object AMRunningMode, RealTimeProtectionEnabled, BehaviorMonitorEnabled, IoavProtectionEnabled | Format-List
Get-PhysicalDisk | Select-Object FriendlyName, MediaType, BusType, Size | Format-Table
Get-Volume | Format-Table
Get-CimInstance Win32_Processor | Select-Object Name, NumberOfLogicalProcessors | Format-Table
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"
$ccache = & "$PSScriptRoot\ccache.ps1" -Directory "$env:RUNNER_TEMP\probe-cache" -Root (Get-Location).Path
# A private directory on D:, because the guard of the test root refuses a shared parent.
$fast = "D:\cp"
New-Item -ItemType Directory $fast -Force | Out-Null
icacls $fast /inheritance:r /grant "${env:USERNAME}:(OI)(CI)F" "*S-1-5-18:(OI)(CI)F" | Out-Null
icacls $fast /setowner $env:USERNAME | Out-Null
$slow = $env:TEMP
function Timed([string]$Label, [scriptblock]$Action) {
  $watch = [Diagnostics.Stopwatch]::StartNew()
  & $Action
  "MEASURE {0}: {1:N1} s" -f $Label, $watch.Elapsed.TotalSeconds
}
$tests = "^(installed_simulate_circuit|installed_tx|installed_upgrade|installed_eval_parts|installed_schematic_check|installed_board_inspect_query|installed_versions_upgrade_checks|unit_coverage_gate|installed_tool_session|installed_roundtrip_line_endings)$"
foreach ($disk in "C", "D") {
  $env:TEMP = $env:TMP = if ($disk -eq "C") { $slow } else { $fast }
  Timed "configure $disk" { cmake -S . -B build/probe-$disk -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCOPPERLINE_REAL_OMC_TESTS=OFF "-DCMAKE_C_COMPILER_LAUNCHER=$ccache" | Select-Object -Last 1 }
  Timed "build $disk (C is a cold cache, D a warm one)" { cmake --build build/probe-$disk | Select-Object -Last 1 }
}
& $ccache --show-stats
foreach ($round in 1) {
  foreach ($setting in "C 3", "D 3", "C 4", "D 4", "D 6") {
    $disk, $jobs = $setting.Split(" ")
    $env:TEMP = $env:TMP = if ($disk -eq "C") { $slow } else { $fast }
    Timed "round $round, tests with TEMP on ${disk}:, $jobs at a time" { ctest --test-dir build/probe-$disk --parallel $jobs --tests-regex $tests | Select-String "sec$|tests passed" }
  }
}
foreach ($disk in "C", "D") {
  $place = Join-Path $(if ($disk -eq "C") { $slow } else { $fast }) "probe"
  New-Item -ItemType Directory $place | Out-Null
  $exe = "build\probe-$disk\copperline.exe"
  Timed "${disk}: 100 starts of copperline" { foreach ($i in 1..100) { & $exe --version | Out-Null } }
  Timed "${disk}: 100 starts of cmake" { foreach ($i in 1..100) { cmake -E true } }
  Timed "${disk}: 100 copies of copperline with one start" { foreach ($i in 1..100) { Copy-Item $exe "$place\c$i.exe"; & "$place\c$i.exe" --version | Out-Null } }
  Timed "${disk}: 5000 files of 4 kB" { foreach ($i in 1..5000) { [IO.File]::WriteAllText("$place\$i.txt", "x" * 4096) } }
  Timed "${disk}: 5 starts of powershell.exe" { foreach ($i in 1..5) { powershell.exe -NoProfile -Command "exit 0" } }
}
exit 0
