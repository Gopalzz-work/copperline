# Use MSVC and the x64 C ABI of the signed MSYS2 UCRT64 jq package.
param(
  [ValidateSet("Debug", "Release", "ASan")] [string] $Mode,
  [string] $Build
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"

$jq = "C:\msys64\ucrt64"
$dll = Get-Item "$jq\bin\libjq-1.dll"
$dir = (New-Item -ItemType Directory -Path "$Build\jq" -Force).FullName
# Do not put GCC's standard headers on the MSVC include path.
Copy-Item "$jq\include\jv.h" $dir
$exports = dumpbin.exe /nologo /exports $dll.FullName | ForEach-Object {
  if ($_ -match '^\s*\d+\s+[0-9A-F]+\s+[0-9A-F]+\s+(jv_\w+)\s*$') { $Matches[1] }
}
if ($exports -notcontains "jv_parse_sized") { throw "Missing jq exports" }
@("LIBRARY $($dll.Name)", "EXPORTS") + $exports | Set-Content "$dir\jq.def" -Encoding ascii
lib.exe /nologo /machine:x64 "/def:$dir\jq.def" "/out:$dir\jq.lib"
$env:PATH += ";$jq\bin"
$options = @()
if ($Mode -eq "ASan") {
  $Mode = "Release"
  $options = @("-DCMAKE_C_FLAGS=/fsanitize=address /Zi", "-DCMAKE_EXE_LINKER_FLAGS=/INCREMENTAL:NO")
}
cmake -S .ci-fixture/prototype -B $Build -G Ninja "-DCMAKE_BUILD_TYPE=$Mode" -DCMAKE_C_COMPILER=cl `
  "-DJQ_INCLUDE=$dir" "-DJQ_LIBRARY=$dir\jq.lib" @options
cmake --build $Build
ctest --test-dir $Build --no-tests=error --output-on-failure --output-junit functional.xml
bun --no-install .github/checks/ctest.mjs "$Build/functional.xml"
