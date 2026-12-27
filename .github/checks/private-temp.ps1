# Put TEMP and TMP on the fast disk of the runner, in a new private directory.
#
# The tests write many small files, and the engine asks Windows to store each one
# before it continues. On drive C: of the runner, 5000 files needed 16.7 seconds, and
# on D: 0.3 seconds (run 51909157854). unit_review and unit_handoff wait for the disk
# most of the time. On C: they reached their limit of 60 seconds in that run.
#
# The TEMP of the runner has a short name, RUNNER~1, and tests found errors with it. So
# the new directory has a short name too. If the disk has no short names, TEMP stays.
# The guard of the test root requires that no other person can write to the directory.
param([Parameter(Mandatory = $true)] [string] $Parent)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
$drive = Split-Path -Qualifier $Parent
if ($env:GITHUB_ACTIONS -eq "true") {
  # Only on the disposable computer of the job: let NTFS make short names on this disk.
  fsutil.exe 8dot3name set $drive 0
}
# The name is long enough for a short name. The path is not longer than that of the
# TEMP of the runner, because the tests make paths near the limit of 260 characters.
$directory = Join-Path $Parent "copperline-temp"
$present = (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName.TrimEnd("\")
if ($directory.Length -gt $present.Length) {
  Write-Output "::warning::$directory is longer than $present, so TEMP stays and the tests are slower."
  return
}
New-Item -ItemType Directory -Path $directory -Force | Out-Null
$short = (New-Object -ComObject Scripting.FileSystemObject).GetFolder($directory).ShortPath
if ((Split-Path -Leaf $short) -notmatch "~") {
  Remove-Item -LiteralPath $directory
  Write-Output "::warning::Drive $drive has no short names, so TEMP stays $env:TEMP and the tests are slower."
  return
}
$user = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
icacls.exe $directory /inheritance:r /grant "*${user}:(OI)(CI)F" "*S-1-5-18:(OI)(CI)F" /Q
if ($LASTEXITCODE -ne 0) { throw "Cannot make the temporary directory private" }
$env:TEMP = $short
$env:TMP = $short
Write-Output "TEMP=$short"
