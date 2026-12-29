#Requires -Version 5.1
# Publisher: VARNETH INTERACTIVE · https://varneth.ru/
[CmdletBinding(SupportsShouldProcess=$true,ConfirmImpact='High')]
param(
    [ValidateSet('Status','InstallPrinter','RemovePrinter','Audit','Protect','ResetBlocks','AuditFolders','ProtectFolders','RestoreFolders')]
    [string]$Action='Status',
    [ValidateRange(3,1000)][int]$Threshold=8,
    [ValidateRange(1,120)][int]$WindowMinutes=5,
    [ValidateRange(1,1440)][int]$BlockMinutes=30,
    [string[]]$TrustedAddress=@(),
    [string[]]$DeniedAddress=@(),
    [switch]$IncludePrivate,
    [ValidateRange(1,30)][int]$PollSeconds=10
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$queue='Remote Desktop PDF'
$driver='Microsoft Print To PDF'
$group='Remote Desktop - Windows logon guard'
$state='HKLM:\SOFTWARE\KodKalcor\RemoteDesktop'
$prefix='RD-LogonGuard-'

function ConvertTo-Address([string]$Text) {
    $ip=$null
    if(![Net.IPAddress]::TryParse($Text,[ref]$ip)){return}
    if($ip.IsIPv4MappedToIPv6){$ip=$ip.MapToIPv4()}
    return $ip
}
function Test-LocalAddress([Net.IPAddress]$Address) {
    if([Net.IPAddress]::IsLoopback($Address) -or $Address.IsIPv6LinkLocal -or
       $Address.IsIPv6Multicast -or $Address.Equals([Net.IPAddress]::IPv6Any)){return $true}
    $b=$Address.GetAddressBytes()
    if($b.Length -eq 16){return !$IncludePrivate -and (($b[0] -band 254) -eq 252)}
    if($b[0] -in 0,127 -or $b[0] -ge 224 -or ($b[0] -eq 169 -and $b[1] -eq 254)){return $true}
    return !$IncludePrivate -and ($b[0] -eq 10 -or ($b[0] -eq 192 -and $b[1] -eq 168) -or
        ($b[0] -eq 172 -and $b[1] -ge 16 -and $b[1] -le 31))
}
function Get-FailedNetworkLogon {
    $filter=@{LogName='Security';Id=4625;StartTime=(Get-Date).AddMinutes(-$WindowMinutes)}
    try {$events=Get-WinEvent -FilterHashtable $filter -MaxEvents 20000 -ErrorAction Stop}
    catch {
        if($_.FullyQualifiedErrorId -like 'NoMatchingEventsFound*'){return}
        throw
    }
    foreach($event in $events) {
        $fields=@{}
        foreach($field in ([xml]$event.ToXml()).Event.EventData.Data){$fields[$field.Name]=$field.InnerText}
        if($fields.LogonType -notin '3','10'){continue}
        $ip=ConvertTo-Address $fields.IpAddress
        if($ip){$ip.ToString()}
    }
}
function Get-GuardRules {
    Get-NetFirewallRule -PolicyStore PersistentStore -ErrorAction Stop |
        Where-Object { $_.Group -eq $group -and $_.Name -like "$prefix*" }
}
function Get-BlockCandidates([string[]]$Addresses,[string[]]$Trusted,[string[]]$Denied) {
    $frequent=@($Addresses | Group-Object | Where-Object { $_.Count -ge $Threshold } |
        Select-Object -ExpandProperty Name)
    foreach($entry in (@($frequent)+@($Denied)|Sort-Object -Unique)) {
        $ip=ConvertTo-Address $entry
        if(!$ip -or (Test-LocalAddress $ip) -or $Trusted -contains $ip.ToString()){continue}
        $ip.ToString()
    }
}
function Invoke-LogonGuard {
    $trusted=@(Get-NetIPAddress | Select-Object -ExpandProperty IPAddress)
    $denied=@()
    foreach($value in $TrustedAddress) {
        $ip=ConvertTo-Address $value
        if(!$ip){throw 'Invalid trusted address'}
        $trusted+=$ip.ToString()
    }
    foreach($value in $DeniedAddress) {
        $ip=ConvertTo-Address $value
        if(!$ip){throw 'Invalid denied address'}
        $denied+=$ip.ToString()
    }
    $held=@{}
    $run=[guid]::NewGuid().ToString()
    try {
        do {
            $failed=@(Get-FailedNetworkLogon)
            $candidates=@(Get-BlockCandidates $failed $trusted $denied)
            if($Action -eq 'Audit') {
                $failed | Group-Object | Select-Object Name,Count,@{Name='WouldBlock';Expression={$candidates -contains $_.Name}}
                foreach($ip in $denied){[pscustomobject]@{Name=$ip;Count=0;WouldBlock=($candidates -contains $ip)}}
                return
            }
            foreach($ip in @($held.Keys)) {
                if((Get-Date) -ge $held[$ip].Until -and $ip -notin $candidates) {
                    Remove-NetFirewallRule -Name $held[$ip].Name -PolicyStore PersistentStore -Confirm:$false
                    $held.Remove($ip)
                    Write-Output "$(Get-Date -Format o) Released $ip"
                }
            }
            foreach($ip in $candidates) {
                if($held.ContainsKey($ip)){continue}
                $name="$prefix$run-$ip"
                New-NetFirewallRule -Name $name -DisplayName "Remote Desktop logon guard $ip" -Group $group -Direction Inbound -Profile Any -Action Block -RemoteAddress $ip -PolicyStore PersistentStore -Confirm:$false | Out-Null
                $held[$ip]=@{Name=$name;Until=(Get-Date).AddMinutes($BlockMinutes)}
                Write-Output "$(Get-Date -Format o) Blocked $ip"
            }
            Start-Sleep -Seconds $PollSeconds
        } while($true)
    } finally {
        foreach($rule in $held.Values){
            Remove-NetFirewallRule -Name $rule.Name -PolicyStore PersistentStore -Confirm:$false -ErrorAction Continue
        }
    }
}
if($Action -eq 'Status') {
    [pscustomobject]@{
        PrinterInstalled=[bool](Get-Printer -Name $queue -ErrorAction SilentlyContinue)
        DriverAvailable=[bool](Get-PrinterDriver -Name $driver -ErrorAction SilentlyContinue)
        GuardRuleCount=@(Get-GuardRules).Count
        DefenderFolderMode=(Get-MpPreference).EnableControlledFolderAccess
    }
    return
}
if($Action -eq 'Audit'){Invoke-LogonGuard;return}
if(!$PSCmdlet.ShouldProcess('Local Windows computer',$Action)){return}
$principal=[Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if(!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Administrator rights are required'}
switch($Action){
    'InstallPrinter' {
        if(!(Get-PrinterDriver -Name $driver -ErrorAction SilentlyContinue)){throw 'Enable Microsoft Print to PDF in Windows first'}
        if(Get-Printer -Name $queue -ErrorAction SilentlyContinue){throw 'Printer name is already in use'}
        Add-Printer -Name $queue -DriverName $driver -PortName 'PORTPROMPT:' -Comment 'Remote Desktop PDF export' -Confirm:$false
    }
    'RemovePrinter' {
        $p=Get-Printer -Name $queue
        if($p.DriverName -ne $driver -or $p.PortName -ne 'PORTPROMPT:' -or $p.Comment -ne 'Remote Desktop PDF export'){throw 'Not a Remote Desktop printer'}
        Remove-Printer -Name $queue -Confirm:$false
    }
    'Protect' {Invoke-LogonGuard}
    'ResetBlocks' {Get-GuardRules | Remove-NetFirewallRule -Confirm:$false}
    'RestoreFolders' {
        $old=Get-ItemPropertyValue -Path $state -Name PreviousMode
        Set-MpPreference -EnableControlledFolderAccess $old -Confirm:$false
        if([int](Get-MpPreference).EnableControlledFolderAccess -eq $old) {
            Remove-ItemProperty -Path $state -Name PreviousMode -Confirm:$false
        } else {throw 'Restore failed. Check Defender policy.'}
    }
    default {
        $mode=[int](Get-MpPreference).EnableControlledFolderAccess
        if($mode -notin 0,1,2 -or ($Action -eq 'AuditFolders' -and $mode -eq 1)){throw 'Refusing to weaken an existing Defender policy'}
        if(!(Test-Path $state)){New-Item $state -Force -Confirm:$false|Out-Null}
        if($null -eq (Get-ItemPropertyValue -Path $state -Name PreviousMode -ErrorAction SilentlyContinue)) {
            New-ItemProperty -Path $state -Name PreviousMode -Value $mode -PropertyType DWord -Confirm:$false|Out-Null
        }
        $next=if($Action -eq 'AuditFolders'){2}else{1}
        Set-MpPreference -EnableControlledFolderAccess $next -Confirm:$false
        if([int](Get-MpPreference).EnableControlledFolderAccess -ne $next){throw 'Check Defender policy.'}
    }
}
