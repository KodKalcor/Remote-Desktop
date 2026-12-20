#include "rd_ai.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    puts("Remote Desktop Host - C11");
    puts("Status: ready; transport and screen capture are next modules.");
    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        rd_ai_command c; char result[768];
        if (rd_ai_parse(line, &c) == 0) rd_ai_execute_preview(&c, result, sizeof(result));
        else strcpy(result, "ERROR: unsupported AI command");
        puts(result);
    }
    return 0;
}
