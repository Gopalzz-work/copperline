# Failure proofs for the compiler cache of the Windows jobs. A program from a warm
# cache must be the program that the compiler makes from the same files.
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"

$folder = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$root = Join-Path $folder ("copperline-ccache-" + [Guid]::NewGuid().ToString("N"))
$source = (New-Item -ItemType Directory -Path "$root\repo\src" -Force).FullName
$include = (New-Item -ItemType Directory -Path "$root\repo\include" -Force).FullName
$cache = "$root\cache"
$log = "$root\ccache.log"
$env:CCACHE_LOGFILE = $log

# Compile and run the program. Its exit code is the value in the header plus the value
# in the source. "hit" tells if the object came from the cache.
function Test-Build([string]$Label, [int]$Expected, [bool]$Hit, [string[]]$More = @()) {
  $ccache = & "$PSScriptRoot\ccache.ps1" -Directory $cache -Root "$root\repo"
  Remove-Item -Path "$root\main.obj", "$root\main.exe", $log -ErrorAction SilentlyContinue
  $text = & $ccache cl /nologo /c /W4 /WX /O2 /showIncludes "/I$include" @More "/Fo$root\main.obj" "$source\main.c" 2>&1 | Out-String
  if ($LASTEXITCODE -ne 0) {
    if ($Expected -eq -1) {
      Write-Host "PASS compiler cache: $Label"
      return
    }
    throw "$Label does not compile: $text"
  }
  if ($Expected -eq -1) { throw "The compiler cache hid an error: $Label" }
  $found = [bool](Select-String -LiteralPath $log -Pattern "Result: (direct|preprocessed)_cache_hit" -Quiet)
  if ($found -ne $Hit) { throw "${Label}: an object from the cache is $found, expected $Hit" }
  link /nologo "/OUT:$root\main.exe" "$root\main.obj"
  if ($LASTEXITCODE -ne 0) { throw "$Label does not link" }
  & "$root\main.exe"
  if ($LASTEXITCODE -ne $Expected) { throw "${Label}: the program gives $LASTEXITCODE, expected $Expected" }
  Write-Host "PASS compiler cache: $Label"
}
function Set-Value([string]$Path, [int]$Value) {
  Set-Content -LiteralPath $Path -Value "#define VALUE $Value" -Encoding ascii
}
$main = "#include ""value.h""`n#ifndef MORE`n#define MORE 0`n#endif`nint main(void) { return VALUE + MORE + 1; }"

try {
  git init -q "$root\repo"
  Set-Value "$include\value.h" 10
  Set-Content -LiteralPath "$source\main.c" -Value $main -Encoding ascii
  Test-Build "first build" 11 $false
  Test-Build "same files use the cache" 11 $true
  Set-Value "$include\value.h" 20
  Test-Build "changed header" 21 $false
  Test-Build "changed option" 26 $false @("/DMORE=5")
  Set-Content -LiteralPath "$source\main.c" -Value $main.Replace("+ 1", "+ 2") -Encoding ascii
  Test-Build "changed source" 22 $false
  Test-Build "changed source from the cache" 22 $true
  Set-Value "$source\value.h" 30
  Test-Build "new header before the first one" 32 $false
  Remove-Item -LiteralPath "$source\value.h"
  Test-Build "new header removed" 22 $true
  Set-Content -LiteralPath "$source\main.c" -Value $main.Replace("{ return", "{ int unused; return") -Encoding ascii
  Test-Build "warning, first time" -1 $false
  Test-Build "warning, second time" -1 $false
  Set-Content -LiteralPath "$source\main.c" -Value $main -Encoding ascii
  Test-Build "source as before" 21 $true
  # Damage each object in the cache.
  $changed = 0
  foreach ($file in Get-ChildItem -LiteralPath $cache -Recurse -File | Where-Object Name -Match "^[0-9a-z]{30,}$") {
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    $middle = [int]($bytes.Length / 2)
    $bytes[$middle] = $bytes[$middle] -bxor 255
    [IO.File]::WriteAllBytes($file.FullName, $bytes)
    $changed += 1
  }
  if ($changed -lt 4) { throw "The cache has only $changed files" }
  Test-Build "damaged cache" 21 $false
  $global:LASTEXITCODE = 0
  Write-Host "PASS compiler cache properties"
} finally {
  Remove-Item -Recurse -Force -LiteralPath $root -ErrorAction SilentlyContinue
}
