#requires -Version 7.2
# Only run in the disposable Windows runner. No background service is installed.
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
if($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or !$IsWindows){
    throw 'This check requires a fresh GitHub-hosted Windows image'
}
if($env:RD_SCOPE -notin 'user','machine'){throw 'Unknown installer scope'}
$user=$env:RD_SCOPE -eq 'user'
$before=$env:RD_BEFORE
$after=$env:RD_AFTER
foreach($version in $before,$after){
    if($version -notmatch '^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}$'){throw 'Invalid version'}
}
if([version]$after -le [version]$before){throw 'Not an upgrade'}
$base=if($user){"$env:LOCALAPPDATA\Programs"}else{$env:ProgramFiles}
$app=Join-Path $base 'KodKalcor\Remote Desktop'
if((Test-Path -LiteralPath $app) -or (Get-Service KodKalcorRemoteDesktop -ErrorAction SilentlyContinue)){
    throw 'Unexpected previous installation'
}
$validator=Join-Path $PSScriptRoot '../windows/Verify-Release.ps1'
$suffix=if($user){'win64-user.msi'}else{'win64.msi'}
$dir=(New-Item -ItemType Directory -Path (Join-Path $env:RUNNER_TEMP 'test-msi')).FullName
function Invoke-VerifiedMsi([string]$version,[string]$action){
    $installer="Remote-Desktop-$version-$suffix"
    $file=Join-Path $dir $installer
    $manifest=Join-Path $dir "$version.updates"
    $url="https://github.com/KodKalcor/Remote-Desktop/releases/download/v$version"
    if($action -eq 'i'){
        Invoke-WebRequest "$url/RemoteDesktop.updates" -OutFile $manifest -MaximumRetryCount 2
        Invoke-WebRequest "$url/$installer" -OutFile $file -MaximumRetryCount 2
    }
    & $validator -Version $version -Catalog $manifest -Path $file
    $log=Join-Path $dir "$action-$version.log"
    $arguments='/'+$action+' "'+$file+'" /quiet /norestart /l*v "'+$log+'"'
    $result=Start-Process "$env:WINDIR\System32\msiexec.exe" -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
    if($result.ExitCode -ne 0){
        Select-String -Path $log -Pattern 'error [0-9]+|Return value 3' | Select-Object -Last 8
        throw "Windows Installer returned $($result.ExitCode)"
    }
}
foreach($version in $before,$after){
    Invoke-VerifiedMsi $version 'i'
    $exes=@(Get-ChildItem -LiteralPath $app -Filter '*.exe' -File)
    if($exes.Count -ne (3-[int]$user)){throw 'Unexpected application file count'}
    if($exes.Name -notcontains 'rd-client.exe' -or $exes.Name -notcontains 'rd-mcp.exe' -or
       ($exes.Name -contains 'rd-service.exe') -eq $user){throw 'Wrong edition installed'}
    if($exes | Where-Object {$_.VersionInfo.ProductVersion -ne $version}){throw 'Wrong version installed'}
    if(Get-Service KodKalcorRemoteDesktop -ErrorAction SilentlyContinue){throw 'Service installed without an opt-in'}
    "Checked $suffix version $version"
}
$catalog=Join-Path $dir 'RemoteDesktop.files'
Invoke-WebRequest "https://github.com/KodKalcor/Remote-Desktop/releases/download/v$after/RemoteDesktop.files" -OutFile $catalog -MaximumRetryCount 2
& $validator -Version $after -Catalog $catalog -Path $exes.FullName
Invoke-VerifiedMsi $after 'x'
if(Test-Path -LiteralPath "$app\rd-client.exe"){throw 'Uninstall failed'}
"Verified upgrade $before to $after and removal of $suffix"
