#include "rd_design.h"
#include "rd_ai.h"
#include "rd_service.h"
#include <stdio.h>
#include <string.h>

#define DEFAULT_PORT 0   /* An available TCP port is advertised by ID. */
#define SERVICE_NAME "RemoteDesktopHost"

static int preview_loop(void) {
    printf("Remote Desktop Host - C11\n");
    printf("Local preview. No actions are executed.\n");

    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        rd_ai_command command;
        char result[768];
        if (rd_ai_parse(line, &command) == 0) {
            rd_ai_execute_preview(&command, result, sizeof(result));
        } else {
            snprintf(result, sizeof(result), "ERROR: unsupported AI command");
        }
        puts(result);
        fflush(stdout);
    }
    return 0;
}

int main(int argc, char **argv) {
    int local_only=0;
    uint16_t port = DEFAULT_PORT;
    int preview = GetFileType(GetStdHandle(STD_INPUT_HANDLE))==FILE_TYPE_PIPE;
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--preview")) preview=1;
        else if (!strcmp(argv[i],"--server")) preview=0;
        else if (!strcmp(argv[i],"--loopback")) local_only=1;
        else if (!strcmp(argv[i],"--port") && i+1<argc) {
            if (rd_pair_port(argv[++i],&port)) return 2;
        } else if (!strcmp(argv[i],"--uninstall")) return rd_service_uninstall(SERVICE_NAME);
        else if (!strcmp(argv[i],"--stop")) return rd_service_stop(SERVICE_NAME);
        else {
            puts("rd-host [--server] [--loopback] [--port N] | --preview | --stop | --uninstall");
            return strcmp(argv[i],"--help") ? 2 : 0;
        }
    }
    if (preview) return preview_loop();
    if (GetConsoleWindow() && GetFileType(GetStdHandle(STD_INPUT_HANDLE))==FILE_TYPE_CHAR) {
        DWORD pid;
        if (GetConsoleProcessList(&pid,1)==1) FreeConsole();
    }
    return rd_share_run(local_only,port);
}
