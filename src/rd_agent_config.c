#include "rd_agent.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* A snippet is generated for the current installation. The app never writes
 * an agent's configuration or changes a global permission. */
static const wchar_t mcp_json[] =
    L"{\r\n  \"mcpServers\": {\r\n    \"remote_desktop\": {\r\n      \"command\": \"%ls\",\r\n      \"args\": []\r\n    }\r\n  }\r\n}";
static const wchar_t stdio_json[] =
    L"{\r\n  \"mcpServers\": {\r\n    \"remote_desktop\": {\r\n      \"type\": \"stdio\",\r\n      \"command\": \"%ls\"\r\n    }\r\n  }\r\n}";
static const rd_agent_preset presets[]={
    {"mcp",L"Любой MCP-клиент (stdio)",L"Добавьте сервер в настройки MCP этого проекта.",mcp_json},
    {"claude",L"Claude Code",L"Файл проекта    .mcp.json",stdio_json},
    {"copilot",L"GitHub Copilot",L"Файл проекта    .mcp.json",stdio_json},
    {"cursor",L"Cursor",L"Файл проекта    .cursor/mcp.json",mcp_json},
    {"gemini",L"Gemini CLI",L"Файл проекта    .gemini/settings.json",
        L"{\r\n  \"mcpServers\": {\r\n    \"remote_desktop\": {\r\n      \"command\": \"%ls\",\r\n      \"timeout\": 60000, \"trust\": false\r\n    }\r\n  }\r\n}"},
    {"opencode",L"OpenCode",L"Файл проекта    opencode.json",
        L"{\r\n  \"mcp\": {\r\n    \"remote_desktop\": {\r\n      \"type\": \"local\",\r\n      \"command\": [\"%ls\"]\r\n    }\r\n  }\r\n}"},
    {"codex",L"Codex",L"Файл проекта    .codex/config.toml",
        L"[mcp_servers.remote_desktop]\r\ncommand = \"%ls\"\r\ntool_timeout_sec = 60"},
    {"vscode",L"VS Code (формат servers)",L"Файл проекта    .vscode/mcp.json",
        L"{\r\n  \"servers\": {\r\n    \"remote_desktop\": {\r\n      \"type\": \"stdio\",\r\n      \"command\": \"%ls\"\r\n    }\r\n  }\r\n}"},
    {"cli",L"Другой агент с запуском программ",L"Пример запроса из PowerShell. Ответ возвращается в JSON.",
        L"'{\"name\":\"session_status\",\"arguments\":{}}' | & '%ls' --call"}
};

int rd_agent_config(const char *format,wchar_t out[RD_CONFIG_CHARS]) {
    wchar_t file[MAX_PATH],escaped[2*MAX_PATH+1];
    DWORD n=GetModuleFileNameW(NULL,file,MAX_PATH);
    if(!n||n>=MAX_PATH)return -1;
    wchar_t *base=wcsrchr(file,L'\\');
    if(!base || (base-file)+1+ARRAYSIZE(L"rd-mcp.exe")>MAX_PATH)return -1;
    wcscpy(base+1,L"rd-mcp.exe");
    int shell=!strcmp(format,"cli"),k=0;
    for(const wchar_t *p=file;*p;p++) {
        if(*p<32||*p==L'"')return -1;
        if(shell&&*p==L'\'')escaped[k++]=L'\'';
        escaped[k++]=*p==L'\\'?L'/':*p;
    }
    escaped[k]=0;
    for(size_t i=0;i<ARRAYSIZE(presets);i++)
        if(!strcmp(format,presets[i].format))
            return swprintf(out,RD_CONFIG_CHARS,presets[i].pattern,escaped)>0?0:-1;
    return -1;
}

const rd_agent_preset *rd_agent_preset_at(size_t index) {
    return index<ARRAYSIZE(presets)?&presets[index]:NULL;
}
