#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [Parameter(Mandatory)][string]$Directory,
    [Parameter(Mandatory)][string]$WindowsBinaries,
    [string]$CertificateThumbprint
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Directory).Path
$base="Remote-Desktop-$Version-win64"
$exes=@('rd-client.exe','rd-host.exe','rd-mcp.exe','rd-relay.exe','rd-service.exe')
$files=@($exes | ForEach-Object {(Get-Item -LiteralPath (Join-Path $WindowsBinaries $_)).FullName})
$files+=@("$root/$base.msi","$root/$base-user.msi")
if($PSBoundParameters.ContainsKey('CertificateThumbprint') -and [string]::IsNullOrWhiteSpace($CertificateThumbprint)){
    throw 'Do not pass an empty certificate thumbprint.'
}
# Reject partial signing, invalid signatures and mixed publisher identities.
$signatures=@(Get-AuthenticodeSignature -LiteralPath $files)
if($signatures.Count -ne $files.Count){throw 'Not all Windows files were inspected.'}
if($CertificateThumbprint -or ($signatures | Where-Object {$_.Status -ne 'NotSigned'})){
    & "$PSScriptRoot/Sign-Windows.ps1" -Mode Verify -Path $files -CertificateThumbprint $CertificateThumbprint
} else {
    Write-Warning 'No Windows Authenticode signatures. Only the project update catalog will identify the release.'
}

$zip=[IO.Compression.ZipFile]::OpenRead("$root/$base.zip")
try {
    $binaries=@($zip.Entries | Where-Object {$_.FullName -match '\.exe$'})
    if($binaries.Count -ne $exes.Count){throw 'Unexpected Windows executables in the ZIP.'}
    foreach($name in $exes){
        $file=Get-Item -LiteralPath (Join-Path $WindowsBinaries $name)
        $entry=$zip.GetEntry("$base/bin/$name")
        if(!$entry -or $entry.Length -ne $file.Length -or $file.VersionInfo.ProductVersion -cne $Version -or
           $file.VersionInfo.CompanyName -cne 'VARNETH INTERACTIVE' -or $file.VersionInfo.OriginalFilename -cne $name){
            throw "Wrong version, publisher or archive entry for $name."
        }
        $stream=$entry.Open()
        try {
            if((Get-FileHash -InputStream $stream).Hash -cne (Get-FileHash -LiteralPath $file.FullName).Hash){
                throw "The ZIP contains a different copy of $name. Sign EXEs before packaging."
            }
        } finally { $stream.Dispose() }
    }
} finally { $zip.Dispose() }
"Verified Windows ZIP contents for $Version"
