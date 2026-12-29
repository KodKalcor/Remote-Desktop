#requires -Version 7.2
# Only run in the disposable Windows runner. No background service is installed.
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
if($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or !$IsWindows){
    throw 'This check requires a fresh GitHub-hosted Windows image'
}
if($env:RD_SCOPE -notin 'user','machine','updater'){throw 'Unknown installer scope'}
$live=$env:RD_SCOPE -eq 'updater'
$user=$env:RD_SCOPE -ne 'machine'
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
# Query the actual installed product, regardless of per-user registry layout.
function Get-MsiProductCode([string]$Path) {
    $db=$installerApi.OpenDatabase($Path,0)
    $query=$db.OpenView("SELECT ``Value`` FROM ``Property`` WHERE ``Property`` = 'ProductCode'")
    try {
        [void]$query.Execute()
        $row=$query.Fetch()
        if(!$row){throw 'Missing MSI product code'}
        return $row.StringData(1)
    } finally { [void]$query.Close() }
}
$installerApi=New-Object -ComObject WindowsInstaller.Installer
function Invoke-VerifiedMsi([string]$version,[string]$action){
    $installer="Remote-Desktop-$version-$suffix"
    $file=Join-Path $dir $installer
    $manifest=Join-Path $dir "$version.updates"
    $url="https://github.com/KodKalcor/Remote-Desktop/releases/download/v$version"
    if($action -in 'i','live'){
        Invoke-WebRequest "$url/RemoteDesktop.updates" -OutFile $manifest -MaximumRetryCount 2
        Invoke-WebRequest "$url/$installer" -OutFile $file -MaximumRetryCount 2
    }
    & $validator -Version $version -Catalog $manifest -Path $file
    if($action -eq 'live'){
        $channel=Join-Path $PSScriptRoot '../updates/v1.txt'
        if((Get-FileHash $channel).Hash -ne (Get-FileHash $manifest).Hash){throw 'Wrong live channel'}
        $driver=Join-Path $dir 'check-app-upgrade.exe'
        & gcc -std=gnu11 -O2 -Wall -Wextra -DRD_TEST_USER_MSI (Join-Path $PSScriptRoot 'release_upgrade.c') -o $driver -luser32
        if($LASTEXITCODE){throw 'Test driver build failed'}
        Push-Location $env:LOCALAPPDATA
        try {
            & $driver auto
            if($LASTEXITCODE){throw 'Update through the installed client failed'}
        } finally {Pop-Location}
        return
    }
    $log=Join-Path $dir "$action-$version.log"
    $arguments='/'+$action+' "'+$file+'" /quiet /norestart /l*v "'+$log+'"'
    $result=Start-Process "$env:WINDIR\System32\msiexec.exe" -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
    if($result.ExitCode -ne 0){
        Select-String -Path $log -Pattern 'error [0-9]+|Return value 3' | Select-Object -Last 8
        throw "Windows Installer returned $($result.ExitCode)"
    }
}
foreach($version in $before,$after){
    $action=if($live -and $version -eq $after){'live'}else{'i'}
    Invoke-VerifiedMsi $version $action
    $exes=@(Get-ChildItem -LiteralPath $app -Filter '*.exe' -File)
    if($exes.Count -ne (3-[int]$user)){throw 'Unexpected application file count'}
    if($exes.Name -notcontains 'rd-client.exe' -or $exes.Name -notcontains 'rd-mcp.exe' -or
       ($exes.Name -contains 'rd-service.exe') -eq $user){throw 'Wrong edition installed'}
    if($exes | Where-Object {$_.VersionInfo.ProductVersion -ne $version}){throw 'Wrong version installed'}
    if([version]$version -ge [version]'1.2.0'){
        foreach($file in $exes){
            $info=$file.VersionInfo
            if($info.CompanyName -ne 'VARNETH INTERACTIVE' -or
               $info.Comments -notlike '*https://varneth.ru/*' -or $info.OriginalFilename -ne $file.Name){
                throw "Incorrect publisher or filename on $($file.Name)"
            }
        }
        $product=Get-MsiProductCode (Join-Path $dir "Remote-Desktop-$version-$suffix")
        if($installerApi.ProductInfo($product,'VersionString') -cne $version -or
           $installerApi.ProductInfo($product,'Publisher') -cne 'VARNETH INTERACTIVE' -or
           $installerApi.ProductInfo($product,'URLInfoAbout') -cne 'https://varneth.ru/'){
            throw 'Missing Windows Installer publisher metadata'
        }
        "Checked publisher and website for $suffix and $($exes.Count) installed binaries"
    }
    if(Get-Service KodKalcorRemoteDesktop -ErrorAction SilentlyContinue){throw 'Service installed without an opt-in'}
    "Checked $suffix version $version"
}
$catalog=Join-Path $dir 'RemoteDesktop.files'
Invoke-WebRequest "https://github.com/KodKalcor/Remote-Desktop/releases/download/v$after/RemoteDesktop.files" -OutFile $catalog -MaximumRetryCount 2
& $validator -Version $after -Catalog $catalog -Path $exes.FullName
Invoke-VerifiedMsi $after 'x'
if(Test-Path -LiteralPath "$app\rd-client.exe"){throw 'Uninstall failed'}
"Verified upgrade $before to $after and removal of $suffix"
