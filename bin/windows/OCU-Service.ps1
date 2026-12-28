# Windows PowerShell 5.1, x64
param([ValidateSet("Install","Status","Uninstall")][string]$Action="Status",
      [string]$Parent,[string]$Account,[switch]$Development)
$ErrorActionPreference="Stop"
$name="OCU_TPM_Service"
$root=Join-Path $env:ProgramFiles "OCU-TpmBroker"
$exe=Join-Path $root "OCU_TPM_Service.exe"
$key="HKLM:\SOFTWARE\OCU\TpmBroker2"
function Invoke-OcuSc {
    & "$env:SystemRoot\System32\sc.exe" @args
    if($LASTEXITCODE -ne 0){throw "Service configuration failed ($LASTEXITCODE)"}
}
$svc=Get-Service $name -ErrorAction SilentlyContinue
if($Action -eq "Status"){
    if(!$svc){"Not installed";return}
    $svc | Select-Object Name,Status,StartType
    Get-FileHash $exe -Algorithm SHA512
    return
}
if(![Environment]::Is64BitProcess -or !([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw "Use elevated 64-bit PowerShell"}
if($Action -eq "Install"){
    if(!$Parent -or !$Account){throw "Specify -Parent and -Account for the standard Windows account running the Parent"}
    $file=Get-Item -LiteralPath $Parent
    if($file -isnot [System.IO.FileInfo] -or $file.Extension -ne '.exe' -or $file.Length -eq 0){throw "Expected a local Parent executable"}
    $parentPath=$file.FullName
    if($parentPath -notmatch '^[A-Za-z]:\\' -or ([IO.DriveInfo]::new($file.Directory.Root.FullName)).DriveType -ne [IO.DriveType]::Fixed){throw "A fixed local drive is required"}
    for($node=$file.Directory;$null -ne $node;$node=$node.Parent){
        if($node.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Unexpected link in Parent path"}
    }
    if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Unexpected Parent link"}
    if(!$parentPath.StartsWith($env:ProgramFiles+'\',[StringComparison]::OrdinalIgnoreCase)){
        if(!$Development){throw "Use -Development only for a trusted local test build outside Program Files"}
        Write-Warning "Development only. Writable dependencies can compromise the approved Parent."
    }
    $source=Join-Path $PSScriptRoot 'OCU_TPM_Service.exe'
    if(!(Test-Path -LiteralPath $source -PathType Leaf)){throw "Place this script beside OCU_TPM_Service.exe"}
    $sid=([Security.Principal.NTAccount]$Account).Translate([Security.Principal.SecurityIdentifier]).Value
    if($sid -notmatch '^S-1-5-21-'){throw "Use a dedicated local or domain user"}
}
if($svc){
    if((Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Services\$name").ImagePath -ne ('"'+$exe+'"')){throw "Unexpected service path"}
    if($svc.Status -ne 'Stopped'){Stop-Service $name}
}
if($Action -eq "Uninstall"){
    if($svc){Invoke-OcuSc delete $name}
    "Service registration removed. Protected files, receipts and TPM data retained."
    return
}
if(!(Test-Path $root)){New-Item $root -ItemType Directory | Out-Null}
foreach($item in @($root,$exe,$parentPath)){
    if((Test-Path -LiteralPath $item) -and ((Get-Item -LiteralPath $item).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Unexpected reparse point"}
}
if($source -ne $exe){Copy-Item -LiteralPath $source -Destination $exe -Force}
if(!(Test-Path $key)){New-Item $key -Force | Out-Null}
$acl=Get-Acl $key
$acl.SetSecurityDescriptorSddlForm('D:P(A;;KA;;;SY)(A;;KA;;;BA)')
Set-Acl $key $acl
Set-ItemProperty $key Parent $parentPath
Set-ItemProperty $key Digest ((Get-FileHash -LiteralPath $parentPath -Algorithm SHA512).Hash.ToLowerInvariant())
Set-ItemProperty $key Sid $sid
if(!$svc){New-Service -Name $name -BinaryPathName ('"'+$exe+'"') -StartupType Manual | Out-Null}
Invoke-OcuSc privs $name SeChangeNotifyPrivilege
Invoke-OcuSc sdset $name "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;CCLCRP;;;$sid)"
"Installed on demand. No TPM changes made."
