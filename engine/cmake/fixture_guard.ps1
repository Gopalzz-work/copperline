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

# Clear the read-only attribute of an item and of all items below it. Remove a
# link to a directory without its target, and never change or enter a target.
function Clear-DeleteBlock([string] $ItemPath) {
  $attributes = [System.IO.File]::GetAttributes($ItemPath)
  $isDirectory = ($attributes -band [System.IO.FileAttributes]::Directory) -ne 0
  if (Test-IsReparse $ItemPath) {
    if ($isDirectory) {
      [System.IO.Directory]::Delete($ItemPath, $false)
    }
    return
  }
  if (($attributes -band [System.IO.FileAttributes]::ReadOnly) -ne 0) {
    [System.IO.File]::SetAttributes($ItemPath, [System.IO.FileAttributes]::Normal)
  }
  if ($isDirectory) {
    foreach ($entry in [System.IO.Directory]::GetFileSystemEntries($ItemPath)) {
      Clear-DeleteBlock $entry
    }
  }
}

function Set-PrivateOwnerAndAcl([string] $ItemPath, [bool] $IsDirectory) {
  $owner = New-Object System.Security.Principal.SecurityIdentifier($currentSid)
  $system = New-Object System.Security.Principal.SecurityIdentifier("S-1-5-18")
  $full = [System.Security.AccessControl.FileSystemRights]::FullControl
  $allow = [System.Security.AccessControl.AccessControlType]::Allow
  if ($IsDirectory) {
    $acl = [System.IO.Directory]::GetAccessControl($ItemPath)
  } else {
    $acl = [System.IO.File]::GetAccessControl($ItemPath)
  }
  $acl.SetOwner($owner)
  $acl.SetAccessRuleProtection($true, $false)
  foreach ($rule in @($acl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier]))) {
    [void]$acl.RemoveAccessRuleSpecific($rule)
  }
  if ($IsDirectory) {
    $inherit = [System.Security.AccessControl.InheritanceFlags]"ContainerInherit, ObjectInherit"
    $none = [System.Security.AccessControl.PropagationFlags]::None
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
      $owner, $full, $inherit, $none, $allow)))
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
      $system, $full, $inherit, $none, $allow)))
    [System.IO.Directory]::SetAccessControl($ItemPath, $acl)
  } else {
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
      $owner, $full, $allow)))
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
      $system, $full, $allow)))
    [System.IO.File]::SetAccessControl($ItemPath, $acl)
  }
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
  $markerAcl = [System.IO.File]::GetAccessControl($marker)
  $markerOwner = $markerAcl.GetOwner([System.Security.Principal.SecurityIdentifier]).Value
  if ($markerOwner -ne $currentSid) {
    Fail "marker is not owned by the current user: $marker"
  }
  if (-not $markerAcl.AreAccessRulesProtected) {
    Fail "marker permissions are not protected: $marker"
  }
  $markerHasFull = $false
  $markerRules = $markerAcl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])
  foreach ($rule in $markerRules) {
    if ($rule.IsInherited -or $rule.AccessControlType -ne [System.Security.AccessControl.AccessControlType]::Allow) {
      Fail "marker has an inherited or denied ACE: $marker"
    }
    $sid = $rule.IdentityReference.Value
    $rights = [int]$rule.FileSystemRights
    if ($sid -eq $currentSid) {
      if (($rights -band $fullControl) -ne $fullControl) {
        Fail "current user lacks full control of marker: $marker"
      }
      $markerHasFull = $true
    } elseif ($sid -ne "S-1-5-18") {
      Fail "marker grants access to another principal: $marker"
    }
  }
  if (-not $markerHasFull) {
    Fail "marker does not grant full control to the current user: $marker"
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
  Set-PrivateOwnerAndAcl $Path $true
  $marker = Join-Path $Path ".copperline-test-marker"
  [System.IO.File]::WriteAllText($marker, "$BuildDir`n")
  Set-PrivateOwnerAndAcl $marker $false
  Test-PrivateRoot $Path
} elseif ($Action -eq "validate") {
  Test-PrivateRoot $Path
} elseif ($Action -eq "remove") {
  if (-not [System.IO.Directory]::Exists($Path) -and -not [System.IO.File]::Exists($Path)) {
    exit 0
  }
  Test-PrivateRoot $Path
  try {
    [System.IO.Directory]::Delete($Path, $true)
  } catch [System.IO.IOException], [System.UnauthorizedAccessException] {
    # A read-only item or a junction stops the deletion.
    Clear-DeleteBlock $Path
    [System.IO.Directory]::Delete($Path, $true)
  }
}
