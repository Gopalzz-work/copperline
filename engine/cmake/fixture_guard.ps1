param(
  [Parameter(Mandatory = $true)]
  [ValidateSet("create", "validate", "remove")]
  [string] $Action,
  [Parameter(Mandatory = $true)]
  [string] $Path,
  [Parameter(Mandatory = $true)]
  [string] $BuildDir
)
$ErrorActionPreference = "Stop"

function Fail([string] $Message) {
  [Console]::Error.WriteLine("fixture guard: $Message")
  exit 1
}

$currentSid = [System.Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$trustedSids = @(
  $currentSid,
  "S-1-5-18",
  "S-1-5-32-544",
  "S-1-3-0"
)
$writeMask = 0x40000000 -bor 0x10000000 -bor 0x2 -bor 0x4 -bor 0x10 -bor 0x40 -bor 0x100 -bor 0x10000 -bor 0x40000 -bor 0x80000

function Test-IsReparse([string] $ItemPath) {
  $attributes = [System.IO.File]::GetAttributes($ItemPath)
  return (($attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0)
}

function Test-SafeParent([string] $ParentPath) {
  if (-not [System.IO.Directory]::Exists($ParentPath)) {
    Fail "parent is not a directory: $ParentPath"
  }
  if (Test-IsReparse $ParentPath) {
    Fail "parent is a reparse point: $ParentPath"
  }
  $acl = [System.IO.Directory]::GetAccessControl($ParentPath)
  $owner = $acl.GetOwner([System.Security.Principal.SecurityIdentifier]).Value
  if ($trustedSids -notcontains $owner) {
    Fail "parent owner is untrusted: $ParentPath"
  }
  $rules = $acl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])
  foreach ($rule in $rules) {
    if ($rule.AccessControlType -ne [System.Security.AccessControl.AccessControlType]::Allow) {
      continue
    }
    $sid = $rule.IdentityReference.Value
    if ($trustedSids -contains $sid) {
      continue
    }
    $rights = [int]$rule.FileSystemRights
    if (($rights -band $writeMask) -ne 0) {
      Fail "parent grants write access to another principal: $ParentPath"
    }
  }
}

function Test-PrivateRoot([string] $RootPath) {
  if (-not [System.IO.Directory]::Exists($RootPath)) {
    Fail "root is not a directory: $RootPath"
  }
  if (Test-IsReparse $RootPath) {
    Fail "root is a reparse point: $RootPath"
  }
  $acl = [System.IO.Directory]::GetAccessControl($RootPath)
  $owner = $acl.GetOwner([System.Security.Principal.SecurityIdentifier]).Value
  if ($owner -ne $currentSid) {
    Fail "root is not owned by the current user: $RootPath"
  }
  if (-not $acl.AreAccessRulesProtected) {
    Fail "root permissions are not protected: $RootPath"
  }
  $fullControl = [int][System.Security.AccessControl.FileSystemRights]::FullControl
  $currentHasFull = $false
  $rules = $acl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])
  foreach ($rule in $rules) {
    if ($rule.IsInherited -or $rule.AccessControlType -ne [System.Security.AccessControl.AccessControlType]::Allow) {
      Fail "root has an inherited or denied ACE: $RootPath"
    }
    $sid = $rule.IdentityReference.Value
    $rights = [int]$rule.FileSystemRights
    if ($sid -eq $currentSid) {
      if (($rights -band $fullControl) -ne $fullControl) {
        Fail "current user lacks full control of root: $RootPath"
      }
      $currentHasFull = $true
    } elseif ($sid -ne "S-1-5-18") {
      Fail "root grants access to another principal: $RootPath"
    }
  }
  if (-not $currentHasFull) {
    Fail "root does not grant full control to the current user: $RootPath"
  }
  $marker = Join-Path $RootPath ".copperline-test-marker"
  if (-not [System.IO.File]::Exists($marker)) {
    Fail "test root marker is missing: $RootPath"
  }
  if (Test-IsReparse $marker) {
    Fail "marker is a reparse point: $marker"
  }
  $markerOwner = [System.IO.File]::GetAccessControl($marker).GetOwner([System.Security.Principal.SecurityIdentifier]).Value
  if ($markerOwner -ne $currentSid) {
    Fail "marker is not owned by the current user: $marker"
  }
  $text = [System.IO.File]::ReadAllText($marker).TrimEnd([char]10, [char]13)
  if ($text -ne $BuildDir) {
    Fail "test root belongs to another build: $RootPath"
  }
}

if ($Action -eq "create") {
  if ([System.IO.Directory]::Exists($Path) -or [System.IO.File]::Exists($Path)) {
    Test-PrivateRoot $Path
    exit 0
  }
  $parent = [System.IO.Path]::GetDirectoryName($Path.TrimEnd('\', '/'))
  if ([string]::IsNullOrEmpty($parent)) {
    Fail "root has no parent directory: $Path"
  }
  Test-SafeParent $parent
  $sddl = "D:P(A;OICI;FA;;;$currentSid)(A;OICI;FA;;;SY)"
  $security = New-Object System.Security.AccessControl.DirectorySecurity
  $security.SetSecurityDescriptorSddlForm($sddl)
  [System.IO.Directory]::CreateDirectory($Path, $security) | Out-Null
  $marker = Join-Path $Path ".copperline-test-marker"
  [System.IO.File]::WriteAllText($marker, "$BuildDir`n")
  Test-PrivateRoot $Path
} elseif ($Action -eq "validate") {
  Test-PrivateRoot $Path
} elseif ($Action -eq "remove") {
  if (-not [System.IO.Directory]::Exists($Path) -and -not [System.IO.File]::Exists($Path)) {
    exit 0
  }
  Test-PrivateRoot $Path
  [System.IO.Directory]::Delete($Path, $true)
}
