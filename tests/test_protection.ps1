# All state-changing paths stop at ShouldProcess. Read only synthetic events.
$ErrorActionPreference='Stop'
$scriptPath=Join-Path $PSScriptRoot '..\windows\Setup-RemoteDesktop.ps1'
. $scriptPath -Action InstallPrinter -WhatIf
foreach($mode in 'RemovePrinter','Protect','ProtectFolders','AuditFolders','RestoreFolders','ResetBlocks') {
    & $scriptPath -Action $mode -WhatIf
}
function Get-WinEvent {
    param($FilterHashtable,$MaxEvents,$ErrorAction)
    if($FilterHashtable.Id -ne 4625 -or $FilterHashtable.LogName -ne 'Security'){throw 'Invalid audit filter'}
    foreach($row in @('10,203.0.113.1','3,::ffff:203.0.113.1','2,203.0.113.2','10,-')) {
        $event=[pscustomobject]@{Row=$row}
        Add-Member -InputObject $event -MemberType ScriptMethod -Name ToXml -Value {
            $type,$ip=$this.Row.Split(',')
            "<Event><EventData><Data Name='LogonType'>$type</Data><Data Name='IpAddress'>$ip</Data></EventData></Event>"
        }
        $event
    }
}
$failed=@(Get-FailedNetworkLogon)
if($failed.Count -ne 2 -or $failed[0] -ne '203.0.113.1' -or $failed[1] -ne $failed[0]){throw 'Wrong logon events'}
$list=@(Get-BlockCandidates ($failed*4+@('203.0.113.3')*7) @('203.0.113.2') @('203.0.113.2','127.0.0.1','::1','192.168.0.1','198.51.100.1'))
if($list.Count -ne 2 -or '203.0.113.1' -notin $list -or '198.51.100.1' -notin $list){throw 'Wrong firewall candidates'}
Write-Output 'Simulated network logon failures, threshold, local and trusted exclusions passed'
