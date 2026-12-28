#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^\d{1,4}\.\d{1,4}\.\d{1,4}$')][string]$Version,
    [Parameter(Mandatory)][string]$Catalog,
    [Parameter(Mandatory)][ValidateNotNullOrEmpty()][string[]]$Path
)
$ErrorActionPreference='Stop'
# Verify a signed catalog from a release against a trusted checkout. Never use
# paths supplied by the catalog to select a file on the user's machine.
$header=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../include/rd_release_key.h')
if($header.Trim() -cnotmatch '^#define RD_RELEASE_KEY_HEX "([a-f0-9]+)"$'){throw 'Invalid public key header'}
$der=[Convert]::FromHexString($Matches[1])
$catalogFile=Get-Item -LiteralPath $Catalog
if(!$catalogFile.Length -or $catalogFile.Length -gt 16384){throw 'Invalid catalog size'}
$bytes=[IO.File]::ReadAllBytes($catalogFile.FullName)
$text=[Text.Encoding]::ASCII.GetString($bytes)
if($text -cnotmatch '\nsig ([0-9a-f]{136,144})\n\z'){throw 'Invalid signature record'}
$signature=[Convert]::FromHexString($Matches[1])
$length=$bytes.Length-$Matches[0].Length+1
$key=[Security.Cryptography.ECDsa]::Create()
try {
    $read=0
    $key.ImportSubjectPublicKeyInfo($der,[ref]$read)
    if($read -ne $der.Length -or !$key.VerifyData($bytes,0,$length,$signature,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.DSASignatureFormat]::Rfc3279DerSequence)){
        throw 'Catalog signature verification failed'
    }
} finally {$key.Dispose()}
$lines=$text.Substring(0,$length-1).Split([char]10)
$packages=$lines[0] -ceq "RDUP1 $Version"
if(!$packages -and $lines[0] -cne "RDFILES1 $Version"){throw 'Unexpected catalog version'}
$entries=@{}
foreach($line in $lines[1..($lines.Length-1)]){
    if($line -cnotmatch '^([a-zA-Z0-9._-]+) ([1-9][0-9]{0,8}) ([0-9a-f]{64})$'){throw 'Invalid catalog entry'}
    $name=if($packages){"Remote-Desktop-$Version-$($Matches[1])"}else{$Matches[1]}
    $entries.Add($name,@{Length=[long]$Matches[2];Hash=$Matches[3]})
}
foreach($entry in $Path){
    $file=Get-Item -LiteralPath $entry
    $expected=$entries[$file.Name]
    if(!$expected -or $file.Length -ne $expected.Length -or
       (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne $expected.Hash){
        throw "Unverified file $($file.Name)"
    }
    "Verified $Version  $($file.Name)"
}
