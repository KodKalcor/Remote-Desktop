#requires -Version 7.2
# The Authenticode identity is independent from the update catalog key.
[CmdletBinding()]
param(
    [ValidateSet('Check','Sign','Verify')][string]$Mode='Check',
    [string[]]$Path,
    [string]$CertificateThumbprint,
    [ValidateSet('CurrentUser','LocalMachine')][string]$CertificateStore='CurrentUser',
    [uri]$TimestampUrl
)
$ErrorActionPreference='Stop'
$publisher='VARNETH INTERACTIVE'
$thumb=($CertificateThumbprint -replace '\s','').ToUpperInvariant()
if($thumb -and $thumb -cnotmatch '^[A-F0-9]{40}$'){throw 'Expected a Windows certificate thumbprint (40 hexadecimal digits).'}
if($Mode -ne 'Check' -and !$Path){throw 'Specify the release files to sign or verify.'}
if($Mode -eq 'Sign' -and !$thumb){throw 'Select a code signing certificate explicitly with -CertificateThumbprint.'}
if($Mode -eq 'Sign' -or $PSBoundParameters.ContainsKey('TimestampUrl')){
    if(!$TimestampUrl -or !$TimestampUrl.IsAbsoluteUri -or $TimestampUrl.Scheme -notin 'http','https' -or
       $TimestampUrl.UserInfo -or $TimestampUrl.Fragment){throw 'Specify the RFC 3161 timestamp URL provided by your CA.'}
}

function Get-PublisherName($cert) {
    $cert.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName,$false)
}

function Assert-WindowsSignature([string]$file) {
    $s=Get-AuthenticodeSignature -LiteralPath $file
    if($s.Status -ne 'Valid' -or $s.SignatureType -ne 'Authenticode' -or !$s.TimeStamperCertificate -or
       (Get-PublisherName $s.SignerCertificate) -ine $publisher -or
       ($thumb -and $s.SignerCertificate.Thumbprint -cne $thumb)){
        throw "Expected a trusted, timestamped $publisher Authenticode signature on $file. Status $($s.Status)."
    }
    & $tool verify /pa /all /tw /q $file | Out-Host
    if($LASTEXITCODE -ne 0){throw "SignTool could not verify every signature on $file."}
    $s.SignerCertificate.Thumbprint
}

$sdk=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'
$tool=Get-ChildItem -Path "$sdk\*\x64\signtool.exe" -File -ErrorAction SilentlyContinue |
    Where-Object {$_.Directory.Parent.Name -match '^\d+\.\d+\.\d+\.\d+$'} |
    Sort-Object {[version]$_.Directory.Parent.Name} -Descending | Select-Object -First 1 -ExpandProperty FullName
if(!$tool -or (Get-AuthenticodeSignature -LiteralPath $tool).Status -ne 'Valid'){
    throw 'Install the signed x64 SignTool from the Windows SDK.'
}
if($Mode -ne 'Verify'){
    $now=Get-Date
    $certs=@(Get-ChildItem -Path "Cert:\$CertificateStore\My" -CodeSigningCert | Where-Object {
        $_.HasPrivateKey -and $_.NotBefore -le $now -and $now -lt $_.NotAfter -and
        (Get-PublisherName $_) -ieq $publisher -and (!$thumb -or $_.Thumbprint -ceq $thumb)
    })
    if(!$certs.Count -and $thumb){throw "No current $publisher code signing certificate with this thumbprint and private key in $CertificateStore\My."}
    if($thumb -and ($certs.Count -ne 1 -or !$certs[0].Verify())){throw 'The selected certificate does not have a trusted Windows chain.'}
    if($Mode -eq 'Check'){
        "SignTool $tool"
        if(!$certs.Count){"No $publisher code signing certificate with private key in $CertificateStore\My."}
        $certs | Select-Object Subject,Thumbprint,NotAfter
        return
    }
}
$files=foreach($p in $Path){
    $item=Get-Item -LiteralPath $p
    if($item.PSIsContainer -or $item.LinkType -or !$item.Length -or
       $item.Name -cnotmatch '^(rd-(client|host|service|relay|mcp|stun)\.exe|Remote-Desktop-\d+\.\d+\.\d+-win64(-user)?\.msi)$'){
        throw "Unexpected Windows package or executable $p"
    }
    if($item.Extension -eq '.exe' -and ($item.VersionInfo.CompanyName -cne $publisher -or
       $item.VersionInfo.OriginalFilename -cne $item.Name)){throw "Unexpected file metadata for $p"}
    $item.FullName
}
foreach($file in $files){
    if($Mode -eq 'Sign' -and (Get-AuthenticodeSignature -LiteralPath $file).Status -eq 'NotSigned'){
        # /sha1 selects the certificate by thumbprint. Both digests are SHA-256.
        $options=@('sign','/q','/s','My','/sha1',$thumb,'/fd','SHA256','/tr',$TimestampUrl.AbsoluteUri,
                   '/td','SHA256','/d','Remote Desktop','/du','https://varneth.ru/')
        if($CertificateStore -eq 'LocalMachine'){$options+='/sm'}
        & $tool @options $file
        if($LASTEXITCODE -ne 0){throw "Authenticode signing or timestamping failed for $file."}
    }
    $thumb=Assert-WindowsSignature $file
    "Verified Authenticode $publisher | $([IO.Path]::GetFileName($file))"
}
