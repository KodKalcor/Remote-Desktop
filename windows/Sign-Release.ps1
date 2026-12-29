#requires -Version 7.2
[CmdletBinding()]
param([switch]$Initialize,[string]$Version,[string]$Directory,[string]$WindowsBinaries,
      [string]$CertificateThumbprint)
$ErrorActionPreference='Stop'
if(!$Initialize -and ($WindowsBinaries -or $PSBoundParameters.ContainsKey('CertificateThumbprint'))){
    $check=@{Version=$Version;Directory=$Directory;WindowsBinaries=$WindowsBinaries}
    if($PSBoundParameters.ContainsKey('CertificateThumbprint')){$check.CertificateThumbprint=$CertificateThumbprint}
    & "$PSScriptRoot/Test-WindowsPackages.ps1" @check
}
$root=Split-Path $PSScriptRoot -Parent
$public=Join-Path $root 'include/rd_release_key.h'
$name='KodKalcor.RemoteDesktop.Release.v1'
$provider=[Security.Cryptography.CngProvider]::MicrosoftSoftwareKeyStorageProvider
if(![Security.Cryptography.CngKey]::Exists($name,$provider)){
    if(!$Initialize -or (Test-Path -LiteralPath $public)){throw 'Use the Windows account that holds the existing release key.'}
    $opts=[Security.Cryptography.CngKeyCreationParameters]::new()
    $opts.Provider=$provider
    $opts.KeyUsage=[Security.Cryptography.CngKeyUsages]::Signing
    $opts.ExportPolicy=[Security.Cryptography.CngExportPolicies]::AllowExport
    $created=[Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256,$name,$opts)
    $created.Dispose()
}
$key=[Security.Cryptography.CngKey]::Open($name,$provider)
$signer=[Security.Cryptography.ECDsaCng]::new($key)
try {
    $hex=[Convert]::ToHexString($signer.ExportSubjectPublicKeyInfo()).ToLowerInvariant()
    $header="#define RD_RELEASE_KEY_HEX ""$hex"""
    if($Initialize -and !(Test-Path -LiteralPath $public)){
        [IO.File]::WriteAllText($public,$header+"`n",[Text.Encoding]::ASCII)
    }
    if([IO.File]::ReadAllText($public).Trim() -cne $header){throw 'Release key mismatch'}
    if($Initialize){'Public signing key ready. The private key remains in the current Windows user key store.';return}
    if($Version -notmatch '^(0|[1-9]\d{0,3})\.(0|[1-9]\d{0,3})\.(0|[1-9]\d{0,3})$'){throw 'Invalid version'}
    $dir=(Resolve-Path -LiteralPath $Directory).Path
    $data="RDUP1 $Version`n"
    $packages='win64.msi','win64-user.msi','win64.zip','android-arm64.apk','linux-x86_64.tar.gz','macos-universal.zip','ios-simulator-arm64.zip','ios-device-arm64-unsigned.zip'
    foreach($suffix in $packages){
        $file=Get-Item -LiteralPath (Join-Path $dir "Remote-Desktop-$Version-$suffix")
        if(!$file.Length -or $file.Length -gt 256MB){throw 'Unexpected file size'}
        $hash=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        $data+="$suffix $($file.Length) $hash`n"
    }
    $bytes=[Text.Encoding]::ASCII.GetBytes($data)
    $sig=$signer.SignData($bytes,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.DSASignatureFormat]::Rfc3279DerSequence)
    $data+='sig '+[Convert]::ToHexString($sig).ToLowerInvariant()+"`n"
    [IO.File]::WriteAllText((Join-Path $dir 'RemoteDesktop.updates'),$data,[Text.Encoding]::ASCII)
    if($WindowsBinaries){
        # A separate, domain-specific catalog also covers the server package,
        # notices and the individual Windows binaries after installation.
        $catalog="RDFILES1 $Version`n"
        $paths=@('rd-client.exe','rd-host.exe','rd-mcp.exe','rd-relay.exe','rd-service.exe') |
            ForEach-Object {Join-Path $WindowsBinaries $_}
        $paths+=@($packages+'nodes-linux-x86_64.tar.gz') | ForEach-Object {Join-Path $dir "Remote-Desktop-$Version-$_"}
        $paths+=@(Join-Path $dir 'RemoteDesktop.updates')
        $paths+=@(Join-Path $dir 'THIRD-PARTY-NOTICES.txt')
        foreach($path in $paths){
            $file=Get-Item -LiteralPath $path
            if(!$file.Length -or $file.Length -gt 256MB){throw 'Unexpected file size'}
            if($file.Extension -eq '.exe' -and $file.VersionInfo.ProductVersion -cne $Version){throw 'Wrong executable version'}
            $hash=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
            $catalog+="$($file.Name) $($file.Length) $hash`n"
        }
        $bytes=[Text.Encoding]::ASCII.GetBytes($catalog)
        $signature=$signer.SignData($bytes,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.DSASignatureFormat]::Rfc3279DerSequence)
        $catalog+='sig '+[Convert]::ToHexString($signature).ToLowerInvariant()+"`n"
        $catalogPath=Join-Path $dir 'RemoteDesktop.files'
        [IO.File]::WriteAllText($catalogPath,$catalog,[Text.Encoding]::ASCII)
        # Restrict the release list to named packages. Never include a key,
        # a local profile or other files that happen to be in this folder.
        $published=($paths + @($catalogPath)) | Where-Object { [IO.Path]::GetExtension($_) -ne '.exe' }
        $sums=foreach($path in $published | Sort-Object { [IO.Path]::GetFileName($_) }){
            (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()+'  '+[IO.Path]::GetFileName($path)
        }
        if($sums.Count -ne 12){throw 'Unexpected file count'}
        [IO.File]::WriteAllLines((Join-Path $dir 'SHA256SUMS.txt'),[string[]]$sums,[Text.Encoding]::ASCII)
    }
} finally {$signer.Dispose();$key.Dispose()}
