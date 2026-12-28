param([Parameter(Mandatory=$true)][string]$Server)
$ErrorActionPreference='Stop'
$serverPath=(Resolve-Path -LiteralPath $Server).Path
$expected=$serverPath.Replace('\','/')
$names='session_status','screenshot','move_mouse','click','double_click','right_click','scroll','drag','type_text','press_key','shortcut','open_app','list_monitors','select_monitor','get_active_window','get_ui_tree','find_text','read_text','wait_for_window','stop_agent'
function Assert-Tools($Catalog) {
    if($Catalog.tools.Count -ne 20 -or (Compare-Object $names $Catalog.tools.name)){throw 'Invalid tool catalog'}
    foreach($tool in $Catalog.tools) {
        if($tool.inputSchema.type -ne 'object' -or $tool.inputSchema.additionalProperties -ne $false){throw $tool.name}
    }
}
Assert-Tools ((& $serverPath --list-tools | Out-String) | ConvertFrom-Json)
foreach($version in '2024-11-05','2025-03-26','2025-06-18','2025-11-25') {
    $requests=@(
        ('{"jsonrpc":"2.0","id":"start","method":"initialize","params":{"protocolVersion":"'+$version+'","capabilities":{},"clientInfo":{"name":"client-test","version":"1"}}}')
        '{"jsonrpc":"2.0","method":"notifications/initialized"}'
        '{"jsonrpc":"2.0","id":2,"method":"tools/list"}'
        '{"jsonrpc":"2.0","id":3,"method":"ping"}'
    )
    $reply=@($requests | & $serverPath | ForEach-Object {ConvertFrom-Json $_})
    if($LASTEXITCODE -or $reply.Count -ne 3 -or $reply[0].id -ne 'start' -or
       $reply[0].result.protocolVersion -ne $version -or $reply[2].id -ne 3){throw "Handshake $version"}
    Assert-Tools $reply[1].result
}
$meta='"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}'
$modern=@(
    ('{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{'+$meta+'}}')
    ('{"jsonrpc":"2.0","id":"list","method":"tools/list","params":{'+$meta+'}}')
    ('{"jsonrpc":"2.0","id":3,"method":"tools/list","params":{'+$meta.Replace('2026-07-28','2099-12-31')+'}}')
    '{"jsonrpc":"2.0","id":4,"method":"server/discover","params":{}}'
    '{"jsonrpc":"2.0","id":5,"method":"tools/list"}'
    ('{"jsonrpc":"2.0","id":6,"method":"tools/call","params":{'+$meta+',"name":"click","arguments":{"x":-1,"y":1}}}')
)
$reply=@($modern | & $serverPath | ForEach-Object { ConvertFrom-Json $_ })
if($LASTEXITCODE -or $reply.Count -ne 6 -or $reply[0].result.supportedVersions -notcontains '2026-07-28' -or
   $reply[1].id -ne 'list' -or $reply[1].result.resultType -ne 'complete' -or
   $reply[2].error.code -ne -32022 -or $reply[3].error.code -ne -32602 -or
   $reply[4].error.code -ne -32002 -or $reply[5].error.code -ne -32602){throw 'Modern protocol checks failed'}
Assert-Tools $reply[1].result
foreach($format in 'mcp','cursor','claude','copilot','gemini','opencode','vscode','codex','cli') {
    $text=(& $serverPath --config $format | Out-String)
    if($LASTEXITCODE){throw "No config for $format"}
    if($format -eq 'codex'){
        if(!$text.Contains('command = "'+$expected+'"')){throw 'Wrong TOML path'}
    } elseif($format -eq 'cli'){
        if(!$text.Contains($expected.Replace("'","''")) -or !$text.Contains('--call')){throw 'Wrong CLI path'}
    } else {
        $config=$text | ConvertFrom-Json
        $exe=switch($format) {
            'opencode' {$config.mcp.remote_desktop.command[0]}
            'vscode' {$config.servers.remote_desktop.command}
            default {$config.mcpServers.remote_desktop.command}
        }
        if($exe -ne $expected){throw "Path mismatch for $format"}
    }
}
foreach($bad in 'not json','{"name":"open_app","arguments":{"app":"other.exe"}}','{"name":"click","arguments":{"x":-1,"y":1}}'){
    $result=($bad | & $serverPath --call) | ConvertFrom-Json
    if($LASTEXITCODE -ne 2 -or !$result.isError){throw 'Invalid CLI request accepted'}
}
'Four handshake versions, discovery, stateless calls, 20 schemas, nine config formats and CLI validation passed'
