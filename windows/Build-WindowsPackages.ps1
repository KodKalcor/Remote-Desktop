#requires -Version 7.2
# Start from a clean CMake installation. Sign after stripping and before WiX or ZIP.
[CmdletBinding()]
param(
    [string]$BuildDirectory='out/desktop',
    [string]$Notices='out/THIRD-PARTY-NOTICES.txt',
    [string]$Wix='out/wix',
    [string]$CertificateThumbprint,
    [ValidateSet('CurrentUser','LocalMachine')][string]$CertificateStore='CurrentUser',
    [uri]$TimestampUrl
)
$ErrorActionPreference='Stop'
$sign=$PSBoundParameters.ContainsKey('CertificateThumbprint') -or
      $PSBoundParameters.ContainsKey('TimestampUrl') -or $PSBoundParameters.ContainsKey('CertificateStore')
$root=Split-Path $PSScriptRoot -Parent
Push-Location $root
try {
    $signer=Join-Path $PSScriptRoot 'Sign-Windows.ps1'
    if($sign){
        if([string]::IsNullOrWhiteSpace($CertificateThumbprint) -or !$TimestampUrl){
            throw 'Both -CertificateThumbprint and -TimestampUrl are required for an Authenticode build.'
        }
        $identity=@{CertificateThumbprint=$CertificateThumbprint;CertificateStore=$CertificateStore}
        & $signer -Mode Check @identity -TimestampUrl $TimestampUrl | Out-Host
    } else {
        Write-Warning 'Building without Authenticode. Windows will not display a verified publisher.'
    }
    $build=(Resolve-Path -LiteralPath $BuildDirectory).Path
    $v=(Get-Item -LiteralPath (Join-Path $build 'rd-client.exe')).VersionInfo.ProductVersion
    if($v -notmatch '^\d+\.\d+\.\d+$'){throw 'Invalid Windows build version.'}
    $name="Remote-Desktop-$v-win64"
    $pkg=Join-Path $root "out/$name"
    $dir=Join-Path $root "out/release-$v"
    if((Test-Path -LiteralPath $pkg) -or (Test-Path -LiteralPath "$dir/RemoteDesktop.updates") -or
       (Test-Path -Path "$dir/$name.*") -or
       (Test-Path -LiteralPath "$dir/$name-user.msi")){
        throw "Use a fresh staging directory and a new release version. Existing output for $v will not be replaced."
    }
    $noticePath=(Resolve-Path -LiteralPath $Notices).Path
    $dark=(Get-Item -LiteralPath (Join-Path $Wix 'dark.exe')).FullName
    $publisher=[IO.File]::ReadAllText((Join-Path $root 'PUBLISHER.txt')).TrimEnd()
    $text=[IO.File]::ReadAllText($noticePath)
    if(!$text.StartsWith($publisher)){$text=$publisher+[Environment]::NewLine+[Environment]::NewLine+$text}
    cmake --install $build --prefix $pkg --component desktop --strip
    if($LASTEXITCODE){throw 'CMake staging failed.'}
    $notice=Join-Path $pkg 'THIRD-PARTY-NOTICES.txt'
    [IO.File]::WriteAllText($notice,$text,[Text.UTF8Encoding]::new($false))
    $exes=@(Get-ChildItem -LiteralPath "$pkg/bin" -File -Filter '*.exe')
    $expected='rd-client.exe','rd-host.exe','rd-mcp.exe','rd-relay.exe','rd-service.exe'
    if($exes.Count -ne 5 -or (Compare-Object $expected $exes.Name -CaseSensitive) -or
       ($exes|Where-Object {$_.VersionInfo.ProductVersion -cne $v -or $_.VersionInfo.CompanyName -cne 'VARNETH INTERACTIVE'})){
        throw 'Unexpected executable, publisher or version in CMake output.'
    }
    if($sign){& $signer -Mode Sign -Path $exes.FullName @identity -TimestampUrl $TimestampUrl}
    $msis=@()
    foreach($user in $true,$false){
        & "$PSScriptRoot/Build-Msi.ps1" -Package $pkg -Notices $notice -Wix $Wix -Version $v -PerUser:$user | Out-Host
        $suffix=if($user){'-user'}else{''}
        $msi=Join-Path $root "out/$name$suffix.msi"
        # Inspect the actual cabinet before signing. Never execute an installation.
        $art=Join-Path $root "out/installer-art$suffix"
        $extract=Join-Path $art ([IO.Path]::GetRandomFileName())
        [void](New-Item -ItemType Directory -Path $extract)
        & $dark -nologo -x $extract $msi "$extract/contents.wxs" | Out-Host
        if($LASTEXITCODE){throw "Cannot inspect $msi."}
        [xml]$meta=Get-Content -Raw -LiteralPath "$extract/contents.wxs"
        if($meta.Wix.Product.Manufacturer -cne 'VARNETH INTERACTIVE' -or $meta.Wix.Product.Version -cne $v){
            throw "Unexpected publisher or version in $msi."
        }
        $items=@{'File/ClientApp'="$pkg/bin/rd-client.exe";'File/McpApp'="$pkg/bin/rd-mcp.exe"
                 'File/Guide'="$root/README.md";'File/Licenses'=$notice}
        if(!$user){$items['File/ServiceApp']="$pkg/bin/rd-service.exe"}
        if(@(Get-ChildItem "$extract/File" -File).Count -ne $items.Count){throw "Unexpected file count in $msi."}
        $items['Binary/WixUI_Bmp_Banner']="$art/Banner.bmp"
        $items['Binary/WixUI_Bmp_Dialog']="$art/Dialog.bmp"
        foreach($key in $items.Keys){
            if((Get-FileHash -LiteralPath "$extract/$key").Hash -cne (Get-FileHash -LiteralPath $items[$key]).Hash){
                throw "Incorrect $key embedded in $msi."
            }
        }
        $msis+=$msi
    }
    if($sign){& $signer -Mode Sign -Path $msis @identity -TimestampUrl $TimestampUrl}
    [void](New-Item -ItemType Directory -Force -Path $dir)
    $zip=Join-Path $dir "$name.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($pkg,$zip,[IO.Compression.CompressionLevel]::Optimal,$true)
    Copy-Item -LiteralPath ($msis+@($notice)) -Destination $dir
    $check=@{Version=$v;Directory=$dir;WindowsBinaries="$pkg/bin"}
    if($sign){$check.CertificateThumbprint=$CertificateThumbprint}
    & "$PSScriptRoot/Test-WindowsPackages.ps1" @check
    "Windows $v ready in $dir"
} finally {Pop-Location}
