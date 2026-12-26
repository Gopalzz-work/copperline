# Get the pinned ccache, set its environment and print its path. ccache keeps the
# objects of the compiler, so that a job compiles only the files that changed.
#
# The key of an object has the content of the compiler, all options, the content of
# the source and the content of each header that the compiler read. ccache does not
# see a new header that has the name of another one and an earlier place in the search
# order. So the names of all headers of the repository are a part of each key too.
# A build without an object in the cache is a normal build. A compile error or a
# warning has no object, so it stays an error. ccache-test.ps1 proves this.
param(
  [Parameter(Mandatory = $true)] [string] $Directory,
  [Parameter(Mandatory = $true)] [string] $Root
)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$name = "ccache-4.14.4-windows-x86_64"
$sha256 = "E3084BD3660319DD27D561EDB95E33A926B11CA1617985EA50ED8A2EC24FE80E"
$folder = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$archive = Join-Path $folder "$name.zip"
if (-not (Test-Path -LiteralPath $archive)) {
  curl.exe -fsSL --retry 2 --retry-delay 5 --connect-timeout 30 --max-time 60 -o $archive "https://github.com/ccache/ccache/releases/download/v4.14.4/$name.zip"
}
if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne $sha256) { throw "ccache checksum mismatch" }
Expand-Archive -LiteralPath $archive -DestinationPath $folder -Force

$headers = @(git -C $Root ls-files --cached --others --exclude-standard "*.h" "*.inc" "*.def") -join "`n"
$hash = [Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($headers))
$env:CCACHE_DIR = $Directory
$env:CCACHE_NAMESPACE = [Convert]::ToHexString($hash)
$env:CCACHE_COMPILERCHECK = "content"
# Ninja gives /showIncludes, so ccache gets the headers from the compiler itself.
$env:CCACHE_DEPEND = "1"
$env:CCACHE_MAXSIZE = "300M"
# A setting of the computer must not make the key weaker.
$env:CCACHE_SLOPPINESS = ""
$env:CCACHE_CONFIGPATH = Join-Path $folder "no-ccache.conf"
Join-Path $folder "$name\ccache.exe"
