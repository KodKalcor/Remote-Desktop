param(
    [Parameter(Mandatory=$true)][string]$Package,
    [Parameter(Mandatory=$true)][string]$Notices,
    [string]$Wix="out/wix",
    [string]$Version="1.1.0",
    [switch]$PerUser
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Push-Location $root
try {
    $packageDir=(Resolve-Path -LiteralPath $Package).Path
    $licenses=(Resolve-Path -LiteralPath $Notices).Path
    $tool=(Resolve-Path -LiteralPath $Wix).Path
    $suffix=if($PerUser){'-user'}else{''}
    $file=if($PerUser){'windows/User.wxs'}else{'windows/RemoteDesktop.wxs'}
    $msi="out/Remote-Desktop-$Version-win64$suffix.msi"
    & "$tool\candle.exe" -nologo -arch x64 "-dPackage=$packageDir" "-dLicenses=$licenses" "-dVersion=$Version" -out "out/RemoteDesktop$suffix.wixobj" $file
    if($LASTEXITCODE){throw 'WiX compile failed'}
    & "$tool\light.exe" -nologo -ext WixUIExtension -ext WixUtilExtension -cultures:ru-ru -out $msi "out/RemoteDesktop$suffix.wixobj"
    if($LASTEXITCODE){throw 'WiX link failed'}
    Get-FileHash -LiteralPath $msi
} finally {Pop-Location}
