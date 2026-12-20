#include "rd_ai.h"
#include <stdio.h>
#include <string.h>

static int has(const char *s, const char *needle) { return strstr(s, needle) != NULL; }

int rd_ai_parse(const char *json, rd_ai_command *c) {
    memset(c, 0, sizeof(*c)); c->action = RD_AI_UNKNOWN;
    if (has(json, "view_screen")) c->action = RD_AI_VIEW_SCREEN;
    else if (has(json, "move_mouse")) c->action = RD_AI_MOVE_MOUSE;
    else if (has(json, "click")) c->action = RD_AI_CLICK;
    else if (has(json, "type_text")) c->action = RD_AI_TYPE_TEXT;
    else if (has(json, "press_key")) c->action = RD_AI_PRESS_KEY;
    else if (has(json, "open_app")) c->action = RD_AI_OPEN_APP;
    else return -1;
    sscanf(json, "%*[^x]x%*[: ]%d", &c->x);
    sscanf(json, "%*[^y]y%*[: ]%d", &c->y);
    const char *a = strstr(json, "argument");
    if (a) sscanf(a, "%*[^:]:%*[ \""]%511[^\""]", c->argument);
    return 0;
}

const char *rd_ai_action_name(rd_ai_action a) {
    static const char *names[] = {"view_screen","move_mouse","click","type_text","press_key","open_app","unknown"};
    return names[a <= RD_AI_UNKNOWN ? a : RD_AI_UNKNOWN];
}

int rd_ai_execute_preview(const rd_ai_command *c, char *out, size_t n) {
    return snprintf(out, n, "PREVIEW: %s x=%d y=%d argument=%s (confirmation required)", rd_ai_action_name(c->action), c->x, c->y, c->argument);
}
