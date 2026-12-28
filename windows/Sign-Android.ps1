#requires -Version 7.2
[CmdletBinding()]
param([switch]$Initialize,[string]$Apk,[string]$OutputPath,[string]$Signer='out/android-sign/apksigner.jar',[string]$JavaHome=$env:JAVA_HOME)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$pin=Join-Path $root 'portable/android/release-cert.sha256'
$folder=Join-Path $env:LOCALAPPDATA 'KodKalcor\Publisher'
$key=Join-Path $folder 'RemoteDesktopAndroid.p12'
$secret=Join-Path $folder 'RemoteDesktopAndroid.dpapi'
$tool=Join-Path $JavaHome 'bin\keytool.exe'
$java=Join-Path $JavaHome 'bin\java.exe'
if(!(Test-Path -LiteralPath $tool)){throw 'JDK required'}
try{
    if(!(Test-Path -LiteralPath $key)){
        if(!$Initialize -or (Test-Path -LiteralPath $pin) -or (Test-Path -LiteralPath $secret)){throw 'Existing Android publisher key required'}
        New-Item -ItemType Directory -Force -Path $folder|Out-Null
        $data=[Security.Cryptography.RandomNumberGenerator]::GetBytes(40)
        [IO.File]::WriteAllBytes($secret,[Security.Cryptography.ProtectedData]::Protect($data,$null,'CurrentUser'))
        $env:RD_MOBILE_PASSWORD=[Convert]::ToHexString($data)
        & $tool -genkeypair -alias remotepublisher -keystore $key -storetype PKCS12 -storepass:env RD_MOBILE_PASSWORD -keyalg RSA -keysize 3072 -validity 12000 -dname "CN=Remote Desktop, O=KodKalcor"
        if($LASTEXITCODE){throw 'Failed creating publisher key'}
    }
    $env:RD_MOBILE_PASSWORD=[Convert]::ToHexString([Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($secret),$null,'CurrentUser'))
    $cert=Join-Path $folder 'Android-public.cer'
    & $tool -exportcert -alias remotepublisher -keystore $key -storepass:env RD_MOBILE_PASSWORD -file $cert
    if($LASTEXITCODE){throw 'Could not verify key'}
    $finger=(Get-FileHash -LiteralPath $cert -Algorithm SHA256).Hash.ToLowerInvariant()
    if($Initialize -and !(Test-Path -LiteralPath $pin)){[IO.File]::WriteAllText($pin,$finger+[char]10)}
    if($finger -ne [IO.File]::ReadAllText($pin).Trim()){throw 'Android signing identity mismatch'}
    if($Initialize){'Android signing identity ready';return}
    if(!$Apk -or !$OutputPath){throw 'Specify input and output package paths'}
    & $java -jar $Signer sign --ks $key --ks-key-alias remotepublisher --ks-pass env:RD_MOBILE_PASSWORD --v4-signing-enabled false --out $OutputPath $Apk
    if($LASTEXITCODE){throw 'APK signing failed'}
    $report=& $java -jar $Signer verify --print-certs --verbose $OutputPath
    if($LASTEXITCODE -or !($report -match "certificate SHA-256 digest: $finger")){throw 'Wrong signer'}
    $report|Where-Object {$_ -match 'scheme v[23] |Number of signers'}
}finally{$env:RD_MOBILE_PASSWORD=$null}
