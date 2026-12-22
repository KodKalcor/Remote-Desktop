#include "rd_ai.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int has_ci(const char *s, const char *needle) {
    size_t n = strlen(needle);
    for (; *s; s++) {
        int i = 0;
        while (i < n && s[i] &&
               tolower((unsigned char)s[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == n) return 1;
    }
    return 0;
}

/* Find an integer value for a JSON-style key:  "key": 123  or "key": "123".
 * Searches for the key name as a standalone word so that e.g. "move_mouse"
 * does not match a hypothetical "mouse" key. Returns 0 on success. */
static int json_key_int(const char *json, const char *key, int *out) {
    size_t klen = strlen(key);
    const char *p = json;
    while ((p = strstr(p, key)) != NULL) {
        /* key must start at a word boundary preceded by '" or start of string */
        if (p != json && !ispunct((unsigned char)p[-1])) { p++; continue; }
        const char *q = p + klen;
        while (*q == ' ' || *q == '\t' || *q == ':') q++;
        if (*q == '"') q++;
        char *end = NULL;
        long v = strtol(q, &end, 10);
        if (end != q) { *out = (int)v; return 0; }
        p += klen;
    }
    return -1;
}

static int json_key_str(const char *json, const char *key, char *out, size_t out_size) {
    size_t klen = strlen(key);
    const char *p = strstr(json, key);
    if (!p) return -1;
    p += klen;
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    if (*p == '"') p++;
    const char *end = strchr(p, '"');
    if (!end) return -1;
    size_t len = (size_t)(end - p);
    if (len >= out_size) len = out_size - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return 0;
}

int rd_ai_parse(const char *json, rd_ai_command *c) {
    memset(c, 0, sizeof(*c));
    c->action = RD_AI_UNKNOWN;
    if (!json) return -1;

    if (has_ci(json, "view_screen")) c->action = RD_AI_VIEW_SCREEN;
    else if (has_ci(json, "move_mouse")) c->action = RD_AI_MOVE_MOUSE;
    else if (has_ci(json, "click")) c->action = RD_AI_CLICK;
    else if (has_ci(json, "type_text")) c->action = RD_AI_TYPE_TEXT;
    else if (has_ci(json, "press_key")) c->action = RD_AI_PRESS_KEY;
    else if (has_ci(json, "open_app")) c->action = RD_AI_OPEN_APP;
    else return -1;

    if (json_key_int(json, "x", &c->x) != 0) c->x = 0;
    if (json_key_int(json, "y", &c->y) != 0) c->y = 0;
    if (json_key_str(json, "argument", c->argument, sizeof(c->argument)) != 0)
        json_key_str(json, "text", c->argument, sizeof(c->argument));
    return 0;
}

const char *rd_ai_action_name(rd_ai_action a) {
    static const char *names[] = {"view_screen","move_mouse","click","type_text","press_key","open_app","unknown"};
    return names[a <= RD_AI_UNKNOWN ? a : RD_AI_UNKNOWN];
}

int rd_ai_execute_preview(const rd_ai_command *c, char *out, size_t n) {
    return snprintf(out, n, "PREVIEW: %s x=%d y=%d argument=%s (confirmation required)",
                    rd_ai_action_name(c->action), c->x, c->y, c->argument);
}
