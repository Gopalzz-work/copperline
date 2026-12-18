param(
  [Parameter(Mandatory = $true)]
  [string] $Root,
  [Parameter(Mandatory = $true)]
  [string] $BuildDir
)
$ErrorActionPreference = "Stop"

function Fail([string] $Message) {
  [Console]::Error.WriteLine("fixture guard check: $Message")
  exit 1
}

$current = [System.Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$full = [int][System.Security.AccessControl.FileSystemRights]::FullControl

function Test-Acl([string] $Label, $Acl, [string] $Path) {
  $owner = $Acl.GetOwner([System.Security.Principal.SecurityIdentifier]).Value
  if ($owner -ne $current) {
    Fail "$Label is not owned by the current user: $Path"
  }
  if (-not $Acl.AreAccessRulesProtected) {
    Fail "$Label permissions are not protected: $Path"
  }
  $hasFull = $false
  $rules = $Acl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])
  foreach ($rule in $rules) {
    if ($rule.IsInherited -or $rule.AccessControlType -ne [System.Security.AccessControl.AccessControlType]::Allow) {
      Fail "$Label has an inherited or denied ACE: $Path"
    }
    $sid = $rule.IdentityReference.Value
    $rights = [int]$rule.FileSystemRights
    if ($sid -eq $current) {
      if (($rights -band $full) -ne $full) {
        Fail "$Label grants insufficient rights to the current user: $Path"
      }
      $hasFull = $true
    } elseif ($sid -ne "S-1-5-18") {
      Fail "$Label grants access to another principal: $Path"
    }
  }
  if (-not $hasFull) {
    Fail "$Label does not grant full control to the current user: $Path"
  }
}

if (-not [System.IO.Directory]::Exists($Root)) {
  Fail "root is missing: $Root"
}
$marker = Join-Path $Root ".copperline-test-marker"
if (-not [System.IO.File]::Exists($marker)) {
  Fail "marker is missing: $Root"
}
Test-Acl "root" ([System.IO.Directory]::GetAccessControl($Root)) $Root
Test-Acl "marker" ([System.IO.File]::GetAccessControl($marker)) $marker
$text = [System.IO.File]::ReadAllText($marker).TrimEnd([char]10, [char]13)
if ($text -ne $BuildDir) {
  Fail "marker build does not match: $marker"
}
exit 0
