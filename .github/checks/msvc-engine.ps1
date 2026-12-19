param(
  [ValidateSet("Debug", "Release")] [string] $Mode = "Release"
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"

$build = "engine-build"
$junitPath = [System.IO.Path]::GetFullPath("$build/functional.xml")
cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$Mode" -DCOPPERLINE_REAL_KICAD_TESTS=OFF
cmake --build $build
ctest --test-dir $build --no-tests=error --output-on-failure --output-junit $junitPath
[xml]$junit = Get-Content $junitPath
foreach ($required in @("unit_path_join", "json_scan_unit", "circuit_json_focused", "circuit_json_inspect", "circuit_builder_contract", "unit_win32_faults", "unit_cmake_config", "installed_circuit_json", "installed_limits", "installed_temp_confinement")) {
  $found = @($junit.testsuite.testcase | Where-Object { $_.name -eq $required -and $_.status -eq "run" })
  if ($found.Count -ne 1) {
    throw "Mandatory Windows engine case did not run: $required"
  }
}
