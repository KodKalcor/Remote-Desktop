/*
 * rd_ai.c - AI command parsing.
 *
 * Proper JSON parser that handles nested objects and arrays correctly.
 * Supports both bare argument forms and tool-call forms.
 */

#include "rd_ai.h"
#include "rd_ai_tools.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ============================================================================
 * Proper JSON parser with full nested object/array support
 * ========================================================================== */

typedef struct json_parser {
    const char *p;
    const char *end;
} json_parser;

/* Skip whitespace */
static void json_skip_ws(json_parser *p) {
    while (p->p < p->end && isspace((unsigned char)*p->p)) p->p++;
}

/* Parse JSON value, returns 1 on success, 0 on error */
/* If 'out' is provided, decodes string/number into it */
static int json_parse_value(json_parser *p, char *out, size_t out_size) {
    json_skip_ws(p);
    if (p->p >= p->end) return 0;

    switch (*p->p) {
        case '"': {
            /* String */
            const char *start = ++p->p;
            size_t o = 0;
            while (p->p < p->end && *p->p != '"') {
                char ch = *p->p++;
                if (ch == '\\' && p->p < p->end) {
                    char esc = *p->p++;
                    switch (esc) {
                        case '"':  ch = '"'; break;
                        case '\\': ch = '\\'; break;
                        case '/':  ch = '/'; break;
                        case 'n':  ch = '\n'; break;
                        case 't':  ch = '\t'; break;
                        case 'r':  ch = '\r'; break;
                        case 'b':  ch = '\b'; break;
                        case 'f':  ch = '\f'; break;
                        case 'u': {
                            /* \uXXXX - BMP only for now */
                            if (p->p + 4 <= p->end) {
                                unsigned cp = (unsigned)strtol(p->p, NULL, 16);
                                p->p += 4;
                                ch = (char)(cp & 0xFF);
                            } else return 0;
                            break;
                        }
                        default: return 0;
                    }
                }
                if (o + 1 < out_size && out) out[o++] = ch;
            }
            if (p->p >= p->end) return 0;  /* unterminated */
            p->p++;  /* closing quote */
            if (out) out[o] = '\0';
            return 1;
        }
        case 't': {
            if (p->p + 4 <= p->end && memcmp(p->p, "true", 4) == 0) {
                p->p += 4;
                return 1;
            }
            return 0;
        }
        case 'f': {
            if (p->p + 5 <= p->end && memcmp(p->p, "false", 5) == 0) {
                p->p += 5;
                return 1;
            }
            return 0;
        }
        case 'n': {
            if (p->p + 4 <= p->end && memcmp(p->p, "null", 4) == 0) {
                p->p += 4;
                return 1;
            }
            return 0;
        }
        case '0': case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9':
        case '-': {
            /* Number */
            char *endptr = NULL;
            long v = strtol(p->p, &endptr, 10);
            if (endptr == p->p) return 0;
            p->p = endptr;
            if (out && out_size >= 32) snprintf(out, out_size, "%ld", v);
            return 1;
        }
        case '{': {
            /* Object - skip but return 1 for valid object */
            int depth = 1;
            p->p++;
            while (p->p < p->end && depth > 0) {
                char ch = *p->p++;
                if (ch == '"') {
                    /* Skip string */
                    while (p->p < p->end && *p->p != '"') {
                        if (*p->p == '\\' && p->p + 1 < p->end) p->p++;
                        p->p++;
                    }
                    if (p->p >= p->end) return 0;
                    p->p++;  /* closing quote */
                } else if (ch == '{' || ch == '[') {
                    depth++;
                } else if (ch == '}' || ch == ']') {
                    depth--;
                }
            }
            return depth == 0 ? 1 : 0;
        }
        case '[': {
            /* Array - skip but return 1 for valid array */
            int depth = 1;
            p->p++;
            while (p->p < p->end && depth > 0) {
                char ch = *p->p++;
                if (ch == '"') {
                    /* Skip string */
                    while (p->p < p->end && *p->p != '"') {
                        if (*p->p == '\\' && p->p + 1 < p->end) p->p++;
                        p->p++;
                    }
                    if (p->p >= p->end) return 0;
                    p->p++;  /* closing quote */
                } else if (ch == '{' || ch == '[') {
                    depth++;
                } else if (ch == '}' || ch == ']') {
                    depth--;
                }
            }
            return depth == 0 ? 1 : 0;
        }
        default:
            return 0;
    }
}

/* Find a key in a JSON object and return pointer to its value */
static int json_find_key_value(const char *json, const char *key, const char **out_val) {
    json_parser p = { json, json + strlen(json) };
    json_skip_ws(&p);
    
    if (p.p >= p.end || *p.p != '{') return 0;
    p.p++;  /* opening brace */
    
    while (p.p < p.end) {
        json_skip_ws(&p);
        if (p.p >= p.end) return 0;
        if (*p.p == '}') return 0;
        
        /* Parse key */
        char keybuf[256];
        if (!json_parse_value(&p, keybuf, sizeof(keybuf))) return 0;
        json_skip_ws(&p);
        if (p.p >= p.end || *p.p != ':') return 0;
        p.p++;  /* colon */
        
        if (strcmp(keybuf, key) == 0) {
            *out_val = p.p;
            return 1;
        }
        
        /* Skip value */
        if (!json_parse_value(&p, NULL, 0)) return 0;
        json_skip_ws(&p);
        if (p.p < p.end && *p.p == ',') p.p++;
    }
    
    return 0;
}

/* Extract integer value for a key */
static int json_key_int(const char *json, const char *key, long *out) {
    const char *val = NULL;
    if (!json_find_key_value(json, key, &val)) return -1;
    
    json_parser p = { val, val + strlen(val) };
    char numbuf[32] = {0};
    if (!json_parse_value(&p, numbuf, sizeof(numbuf)) || numbuf[0] == '\0')
        return -1;

    char *end = NULL;
    long v = strtol(numbuf, &end, 10);
    if (end == numbuf) return -1;
    *out = v;
    return 0;
}

/* Extract string value for a key */
static int json_key_str(const char *json, const char *key, char *out, size_t out_size) {
    const char *val = NULL;
    if (!json_find_key_value(json, key, &val)) return -1;
    
    json_parser p = { val, val + strlen(val) };
    if (!json_parse_value(&p, out, out_size)) return -1;
    return 0;
}

/* Case-insensitive whole-word search (word = run of [A-Za-z_]). */
static int has_word_ci(const char *s, const char *needle) {
    size_t n = strlen(needle);
    for (const char *p = s; *p; p++) {
        int i = 0;
        while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i != n) continue;
        if (p > s && isalnum((unsigned char)p[-1])) continue;
        if (isalnum((unsigned char)p[n])) continue;
        return 1;
    }
    return 0;
}

/* ============================================================================
 * Action detection
 * ========================================================================== */

static rd_ai_action detect_action(const char *json) {
    /* Whole-word scan works on both bare payloads and tool-call payloads
     * ("tool":"move_mouse", ...): the name appears inside the string. */
    if (has_word_ci(json, "view_screen"))
        return RD_AI_VIEW_SCREEN;
    if (has_word_ci(json, "move_mouse") || has_word_ci(json, "mousemove"))
        return RD_AI_MOVE_MOUSE;
    if (has_word_ci(json, "click"))
        return RD_AI_CLICK;
    if (has_word_ci(json, "type_text") || has_word_ci(json, "type"))
        return RD_AI_TYPE_TEXT;
    if (has_word_ci(json, "press_key") || has_word_ci(json, "key"))
        return RD_AI_PRESS_KEY;
    if (has_word_ci(json, "open_app") || has_word_ci(json, "open"))
        return RD_AI_OPEN_APP;
    if (has_word_ci(json, "get_windows"))
        return RD_AI_GET_WINDOWS;
    if (has_word_ci(json, "get_processes"))
        return RD_AI_GET_PROCESSES;
    if (has_word_ci(json, "execute_command") || has_word_ci(json, "shell"))
        return RD_AI_EXECUTE_COMMAND;
    if (has_word_ci(json, "read_file"))
        return RD_AI_READ_FILE;
    if (has_word_ci(json, "write_file"))
        return RD_AI_WRITE_FILE;
    if (has_word_ci(json, "list_dir"))
        return RD_AI_LIST_DIR;
    if (has_word_ci(json, "screenshot"))
        return RD_AI_SCREENSHOT;
    if (has_word_ci(json, "get_clipboard"))
        return RD_AI_GET_CLIPBOARD;
    if (has_word_ci(json, "set_clipboard") || has_word_ci(json, "copy"))
        return RD_AI_SET_CLIPBOARD;
    if (has_word_ci(json, "wait") || has_word_ci(json, "sleep"))
        return RD_AI_WAIT;
    if (has_word_ci(json, "find_image"))
        return RD_AI_FIND_IMAGE;
    if (has_word_ci(json, "ocr"))
        return RD_AI_OCR;
    if (has_word_ci(json, "ui_tree") || has_word_ci(json, "ui_elements"))
        return RD_AI_UI_TREE;
    return RD_AI_UNKNOWN;
}

/* ============================================================================
 * Public API
 * ========================================================================== */

int rd_ai_parse(const char *json, rd_ai_command *c) {
    memset(c, 0, sizeof(*c));
    c->action = RD_AI_UNKNOWN;
    if (!json) return -1;

    c->action = detect_action(json);
    if (c->action == RD_AI_UNKNOWN) return -1;

    long x = 0, y = 0;
    if (json_key_int(json, "x", &x) == 0) c->x = (int)x;
    if (json_key_int(json, "y", &y) == 0) c->y = (int)y;

    /* Primary string argument, tool-specific key first, then generic keys */
    static const char *arg_keys[] = {
        "text", "key", "app", "path", "command", "ms", "button",
        "argument", "value", "str", "data",
    };
    int found = 0;
    for (size_t i = 0; i < sizeof(arg_keys) / sizeof(arg_keys[0]); i++) {
        char buf[512];
        if (json_key_str(json, arg_keys[i], buf, sizeof(buf)) == 0) {
            strncpy(c->argument, buf, sizeof(c->argument) - 1);
            found = 1;
            break;
        }
    }
    if (!found) c->argument[0] = '\0';
    return 0;
}

const char *rd_ai_action_name(rd_ai_action a) {
    static const char *names[] = {
        [RD_AI_VIEW_SCREEN] = "view_screen",
        [RD_AI_MOVE_MOUSE]  = "move_mouse",
        [RD_AI_CLICK]       = "click",
        [RD_AI_TYPE_TEXT]   = "type_text",
        [RD_AI_PRESS_KEY]   = "press_key",
        [RD_AI_OPEN_APP]    = "open_app",
        [RD_AI_GET_WINDOWS] = "get_windows",
        [RD_AI_GET_PROCESSES] = "get_processes",
        [RD_AI_EXECUTE_COMMAND] = "execute_command",
        [RD_AI_READ_FILE]  = "read_file",
        [RD_AI_WRITE_FILE] = "write_file",
        [RD_AI_LIST_DIR]   = "list_dir",
        [RD_AI_SCREENSHOT] = "screenshot",
        [RD_AI_GET_CLIPBOARD] = "get_clipboard",
        [RD_AI_SET_CLIPBOARD] = "set_clipboard",
        [RD_AI_WAIT]       = "wait",
        [RD_AI_FIND_IMAGE] = "find_image",
        [RD_AI_OCR]        = "ocr",
        [RD_AI_UI_TREE]    = "ui_tree",
        [RD_AI_UNKNOWN]    = "unknown",
    };
    if (a < 0 || a > RD_AI_UNKNOWN) return "unknown";
    return names[a];
}

int rd_ai_action_tool(rd_ai_action action) {
    /* rd_ai_tool_type is a 1:1 extension; values line up by position. */
    switch (action) {
        case RD_AI_VIEW_SCREEN:    return 0; /* RD_AI_TOOL_VIEW_SCREEN */
        case RD_AI_MOVE_MOUSE:     return 1;
        case RD_AI_CLICK:          return 2;
        case RD_AI_TYPE_TEXT:      return 3;
        case RD_AI_PRESS_KEY:      return 4;
        case RD_AI_OPEN_APP:       return 5;
        case RD_AI_GET_WINDOWS:    return 6;
        case RD_AI_GET_PROCESSES:  return 7;
        case RD_AI_EXECUTE_COMMAND:return 8;
        case RD_AI_READ_FILE:      return 9;
        case RD_AI_WRITE_FILE:     return 10;
        case RD_AI_LIST_DIR:       return 11;
        case RD_AI_SCREENSHOT:     return 12;
        case RD_AI_GET_CLIPBOARD:  return 13;
        case RD_AI_SET_CLIPBOARD:  return 14;
        case RD_AI_WAIT:           return 15;
        case RD_AI_FIND_IMAGE:     return 16;
        case RD_AI_OCR:            return 17;
        case RD_AI_UI_TREE:        return 18;
        case RD_AI_UNKNOWN:        default:  return -1;
    }
}

int rd_ai_execute_preview(const rd_ai_command *c, char *out, size_t n) {
    if (!out || n == 0) return -1;
    return snprintf(out, n, "PREVIEW: %s x=%d y=%d argument=%s (confirmation required)",
                    rd_ai_action_name(c->action), c->x, c->y, c->argument);
}