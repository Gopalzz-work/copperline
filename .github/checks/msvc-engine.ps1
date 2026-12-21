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
foreach ($required in @("unit_path_join", "unit_win32_faults", "unit_cmake_config", "unit_json_scan", "unit_requirements", "unit_requirements_json", "unit_requirements_operation", "unit_requirements_cli", "unit_requirements_fixtures", "unit_requirements_operation_fixtures", "installed_requirements_cli", "installed_limits", "installed_temp_confinement")) {
  $found = @($junit.testsuite.testcase | Where-Object { $_.name -eq $required -and $_.status -eq "run" })
  if ($found.Count -ne 1) {
    throw "Mandatory Windows engine case did not run: $required"
  }
}
