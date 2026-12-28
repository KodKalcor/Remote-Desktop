#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('^(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})\.(0|[1-9][0-9]{0,3})\z')]
    [string]$Version,
    [switch]$Promote
)
# Fetch public, fixed filenames only. A successful check performs no git writes.
$ErrorActionPreference = 'Stop'
$channel = Join-Path $PSScriptRoot '../updates/v1.txt'
$old = Get-Content -LiteralPath $channel -TotalCount 1
if ($old -cnotmatch '^RDUP1 ([0-9]+\.[0-9]+\.[0-9]+)$') { throw 'Invalid local channel' }
$previous = [version]$Matches[1]
if ($Promote -and [version]$Version -le $previous) { throw 'Use a strictly newer release' }
$base = "https://github.com/KodKalcor/Remote-Desktop/releases/download/v$Version"
$apps = @(
    'win64.msi', 'win64-user.msi', 'win64.zip', 'android-arm64.apk',
    'linux-x86_64.tar.gz', 'macos-universal.zip',
    'ios-simulator-arm64.zip', 'ios-device-arm64-unsigned.zip'
) | ForEach-Object { "Remote-Desktop-$Version-$_" }
$assets = $apps + @("Remote-Desktop-$Version-nodes-linux-x86_64.tar.gz",
                     'RemoteDesktop.updates', 'THIRD-PARTY-NOTICES.txt')
$files = $assets + @('RemoteDesktop.files','SHA256SUMS.txt')
$verify = Join-Path $PSScriptRoot 'Verify-Release.ps1'
$token = [guid]::NewGuid().ToString('N')
$temp = [IO.Directory]::CreateDirectory((Join-Path ([IO.Path]::GetTempPath()) "rd-verify-$token")).FullName
$stage = "$channel.$token"
$client = [Net.Http.HttpClient]::new()
try {
    $client.Timeout = [TimeSpan]::FromMinutes(3)
    $client.DefaultRequestHeaders.UserAgent.ParseAdd('RemoteDesktop-ReleaseCheck/1')
    foreach ($name in $files) {
        $limit = if ($name -in 'SHA256SUMS.txt','RemoteDesktop.files','RemoteDesktop.updates') { 16KB } else { 256MB }
        $response = $client.GetAsync("$base/$name",[Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
        try {
            $length = $response.Content.Headers.ContentLength
            if ($response.StatusCode -ne 200 -or $response.RequestMessage.RequestUri.Scheme -ne 'https' -or
                !$length -or $length -gt $limit) { throw "Unavailable or unexpected size for $name" }
            $output = [IO.File]::Open((Join-Path $temp $name), 'CreateNew', 'Write', 'None')
            try {
                $response.Content.CopyToAsync($output).WaitAsync($client.Timeout).GetAwaiter().GetResult() | Out-Null
                if ($output.Length -ne $length) { throw "Incomplete download for $name" }
            } finally { $output.Dispose() }
        } finally { $response.Dispose() }
    }

    $manifest = Join-Path $temp 'RemoteDesktop.updates'
    $catalog = Join-Path $temp 'RemoteDesktop.files'
    $packages = $apps | ForEach-Object { Join-Path $temp $_ }
    $covered = $assets | ForEach-Object { Join-Path $temp $_ }
    & $verify -Version $Version -Catalog $manifest -Path $packages | Out-Null
    & $verify -Version $Version -Catalog $catalog -Path $covered | Out-Null
    $sums = Get-Content -LiteralPath (Join-Path $temp 'SHA256SUMS.txt')
    if ($sums.Count -ne ($files.Count - 1)) { throw 'Unexpected checksum count' }
    foreach ($name in $files) {
        if ($name -eq 'SHA256SUMS.txt') { continue }
        $hash = (Get-FileHash -LiteralPath (Join-Path $temp $name) -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($sums -cnotcontains "$hash  $name") { throw "Invalid checksum for $name" }
    }
    "Verified $($files.Count) public files and both signatures for $Version"
    if ($Promote) {
        [IO.File]::Copy($manifest, $stage)
        if ((Get-Content -LiteralPath $channel -TotalCount 1) -cne $old) { throw 'Local channel changed during verification' }
        [IO.File]::Move($stage, $channel, $true)
        "Updated the local updates/v1.txt from $previous to $Version. Review and push the signed file separately."
    }
} finally {
    $client.Dispose()
    [IO.File]::Delete($stage)
    foreach ($name in $files) { [IO.File]::Delete((Join-Path $temp $name)) }
    [IO.Directory]::Delete($temp, $false)
}
