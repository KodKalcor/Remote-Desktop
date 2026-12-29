#include "rd_ai_tools.h"
#include "rd_screen_analyze.h"
#include "rd_nl_parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

/* JSON parsing - tolerant flat scan that works for nested objects too.
 * Keys are located as quoted strings ("key") so that a search for "x"
 * does not collide with keys like "px" or with "x" inside string values.
 * String values are decoded, so escaped quotes/backslashes survive. */

/* Find the value of a quoted key anywhere in the JSON. On success *val
 * points just past the colon. */
static int json_find_key(const char *json, const char *key, const char **val) {
    char quoted[64];
    size_t klen = strlen(key);
    if (klen + 3 >= sizeof(quoted)) return 0;
    quoted[0] = '"';
    memcpy(quoted + 1, key, klen);
    quoted[klen + 1] = '"';
    quoted[klen + 2] = '\0';

    const char *p = json;
    while ((p = strstr(p, quoted)) != NULL) {
        const char *v = p + klen + 2;
        while (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r') v++;
        if (*v == ':') {
            *val = v + 1;
            return 1;
        }
        p += klen + 2; /* keep searching past this hit */
    }
    return 0;
}

static void json_skip_ws(const char **v) {
    while (*v && (**v == ' ' || **v == '\t' || **v == '\n' || **v == '\r')) (*v)++;
}

/* Decode a JSON string value (must start at the opening quote) into out.
 * Returns 0 on success, -1 if not a string. */
static int json_decode_string(const char *p, char *out, size_t out_size) {
    if (out_size == 0) return -1;
    if (*p != '"') return -1;
    p++;
    size_t o = 0;
    while (*p && *p != '"') {
        char ch = *p++;
        if (ch == '\\' && *p) {
            switch (*p++) {
            case '"':  ch = '"'; break;
            case '\\': ch = '\\'; break;
            case '/':  ch = '/'; break;
            case 'n':  ch = '\n'; break;
            case 't':  ch = '\t'; break;
            case 'r':  ch = '\r'; break;
            case 'b':  ch = '\b'; break;
            case 'f':  ch = '\f'; break;
            case 'u':  {
                /* \uXXXX: emit the code point as one byte (BMP best effort) */
                unsigned v = 0;
                for (int i = 0; i < 4 && *p; i++) {
                    char hexc = *p++;
                    int d;
                    if (hexc >= '0' && hexc <= '9') d = hexc - '0';
                    else if (hexc >= 'a' && hexc <= 'f') d = hexc - 'a' + 10;
                    else if (hexc >= 'A' && hexc <= 'F') d = hexc - 'A' + 10;
                    else { d = 0; break; }
                    v = v * 16 + (unsigned)d;
                }
                ch = (char)(v & 0xFF);
                break;
            }
            default: ch = 0; break;
            }
        }
        if (o + 1 < out_size) out[o++] = ch;
    }
    if (*p != '"') return -1;
    out[o] = '\0';
    return 0;
}

static int json_get_string(const char *json, const char *key, char *out, size_t out_size) {
    const char *v = NULL;
    if (out_size == 0) return -1;
    if (!json || !json_find_key(json, key, &v)) return -1;
    json_skip_ws(&v);
    out[0] = '\0';
    if (*v == '"') return json_decode_string(v, out, out_size);
    /* Bare value (number/bool/null): copy raw up to the next , } ] */
    size_t o = 0;
    while (*v && !strchr(",}]", *v) && o + 1 < out_size) out[o++] = *v++;
    out[o] = '\0';
    return 0;
}

static int json_get_int(const char *json, const char *key, int *out) {
    const char *v = NULL;
    if (!json || !json_find_key(json, key, &v)) return -1;
    json_skip_ws(&v);
    const char *s = (*v == '"') ? v + 1 : v; /* allow "123" */
    char *stop = NULL;
    long num = strtol(s, &stop, 10);
    if (stop == s) return -1;
    *out = (int)num;
    return 0;
}

static int json_get_bool(const char *json, const char *key, int *out) {
    const char *v = NULL;
    if (!json || !json_find_key(json, key, &v)) return -1;
    json_skip_ws(&v);
    if (strncmp(v, "true", 4) == 0) { *out = 1; return 0; }
    if (strncmp(v, "false", 5) == 0) { *out = 0; return 0; }
    if (isdigit((unsigned char)v[0])) { *out = atoi(v); return 0; }
    return -1;
}

/* Escape a string for embedding inside JSON double quotes */
static void ai_json_escape(char *dst, size_t dst_size, const char *src) {
    size_t o = 0;
    for (; *src && o + 2 < dst_size; src++) {
        switch (*src) {
        case '"':  dst[o++] = '\\'; dst[o++] = '"'; break;
        case '\\': dst[o++] = '\\'; dst[o++] = '\\'; break;
        case '\n': dst[o++] = '\\'; dst[o++] = 'n'; break;
        case '\r': dst[o++] = '\\'; dst[o++] = 'r'; break;
        case '\t': dst[o++] = '\\'; dst[o++] = 't'; break;
        default:   dst[o++] = *src; break;
        }
    }
    dst[o] = '\0';
}

/* Internal tool handler */
typedef struct rd_ai_tool_handler {
    rd_ai_tool_type type;
    const rd_ai_tool_def *def;
    int (*handler)(const char *args, char **result, void *user_data);
    void *user_data;
} rd_ai_tool_handler;

/* Internal SDK structure */
struct rd_ai_sdk {
    rd_ai_sdk_config config;
    rd_ai_tool_handler *handlers;
    int handler_count;
    int handler_capacity;
    char *tools_schema;
    CRITICAL_SECTION lock;
};



/* Generate random ID */
static void generate_id(char *buf, size_t size) {
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    srand((unsigned int)(counter.QuadPart ^ (counter.QuadPart >> 32)));

    for (size_t i = 0; i < size - 1; i++) {
        buf[i] = chars[rand() % (sizeof(chars) - 1)];
    }
    buf[size - 1] = '\0';
}

/* Get timestamp in microseconds */
static uint64_t get_timestamp_us(void) {
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return counter.QuadPart * 1000000ULL / freq.QuadPart;
}

/* Default tool handlers */
static int tool_view_screen([[maybe_unused]] const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.capture) {
        *result = strdup("{\"error\":\"Screen capture not available\"}");
        return -1;
    }

    rd_frame_info info;
    size_t buffer_size = 1920 * 1080 * 4;
    uint8_t *buffer = malloc(buffer_size);

    int ret = rd_screen_capture_frame(sdk->config.capture, &info, buffer, buffer_size);
    if (ret != 0) {
        free(buffer);
        *result = strdup("{\"error\":\"Failed to capture screen\"}");
        return -1;
    }

    /* Return base64 encoded image info */
    char *json = malloc(512);
    snprintf(json, 512,
        "{\"width\":%u,\"height\":%u,\"format\":\"bgra32\",\"timestamp\":%llu,\"frame_number\":%u,\"data_size\":%zu}",
        info.width, info.height, info.timestamp_us, info.frame_number, info.data_size);
    *result = json;
    free(buffer);
    return 0;
}

static int tool_move_mouse(const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.injector) {
        *result = strdup("{\"error\":\"Input injector not available\"}");
        return -1;
    }

    int x, y;
    json_get_int(args, "x", &x);
    json_get_int(args, "y", &y);

    int absolute = 1;
    json_get_bool(args, "absolute", &absolute);

    int ret = rd_input_mouse_move(sdk->config.injector, x, y, absolute);
    *result = ret == 0 ? strdup("{\"success\":true}") : strdup("{\"error\":\"Failed to move mouse\"}");
    return ret;
}

static int tool_click(const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.injector) {
        *result = strdup("{\"error\":\"Input injector not available\"}");
        return -1;
    }

    int x = -1, y = -1;
    json_get_int(args, "x", &x);
    json_get_int(args, "y", &y);

    char button_str[32] = "left";
    json_get_string(args, "button", button_str, sizeof(button_str));

    rd_mouse_button button = RD_MOUSE_LEFT;
    if (strcmp(button_str, "right") == 0) button = RD_MOUSE_RIGHT;
    else if (strcmp(button_str, "middle") == 0) button = RD_MOUSE_MIDDLE;

    int count = 1;
    json_get_int(args, "count", &count);

    if (x >= 0 && y >= 0) {
        rd_input_mouse_move(sdk->config.injector, x, y, 1);
        Sleep(10);
    }

    for (int i = 0; i < count; i++) {
        rd_input_mouse_button(sdk->config.injector, button, 1);
        Sleep(10);
        rd_input_mouse_button(sdk->config.injector, button, 0);
        if (i < count - 1) Sleep(50);
    }

    *result = strdup("{\"success\":true}");
    return 0;
}

static int tool_type_text(const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.injector) {
        *result = strdup("{\"error\":\"Input injector not available\"}");
        return -1;
    }

    char text[1024];
    if (json_get_string(args, "text", text, sizeof(text)) != 0) {
        *result = strdup("{\"error\":\"Missing text parameter\"}");
        return -1;
    }

    int ret = rd_input_text(sdk->config.injector, text);
    *result = ret == 0 ? strdup("{\"success\":true}") : strdup("{\"error\":\"Failed to type text\"}");
    return ret;
}

static int tool_press_key(const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.injector) {
        *result = strdup("{\"error\":\"Input injector not available\"}");
        return -1;
    }

    char key_str[64];
    if (json_get_string(args, "key", key_str, sizeof(key_str)) != 0) {
        *result = strdup("{\"error\":\"Missing key parameter\"}");
        return -1;
    }

    /* Parse key combination (e.g., "ctrl+c", "alt+tab", "enter") */
    rd_key_code keys[16];
    int key_count = 0;
    char *token = strtok(key_str, "+");
    while (token && key_count < 16) {
        /* Map string to key code */
        if (strcmp(token, "ctrl") == 0 || strcmp(token, "control") == 0) keys[key_count++] = RD_KEY_CTRL;
        else if (strcmp(token, "alt") == 0) keys[key_count++] = RD_KEY_ALT;
        else if (strcmp(token, "shift") == 0) keys[key_count++] = RD_KEY_SHIFT;
        else if (strcmp(token, "win") == 0 || strcmp(token, "super") == 0) keys[key_count++] = RD_KEY_LWIN;
        else if (strcmp(token, "enter") == 0) keys[key_count++] = RD_KEY_ENTER;
        else if (strcmp(token, "tab") == 0) keys[key_count++] = RD_KEY_TAB;
        else if (strcmp(token, "esc") == 0 || strcmp(token, "escape") == 0) keys[key_count++] = RD_KEY_ESCAPE;
        else if (strcmp(token, "space") == 0) keys[key_count++] = RD_KEY_SPACE;
        else if (strcmp(token, "up") == 0) keys[key_count++] = RD_KEY_UP;
        else if (strcmp(token, "down") == 0) keys[key_count++] = RD_KEY_DOWN;
        else if (strcmp(token, "left") == 0) keys[key_count++] = RD_KEY_LEFT;
        else if (strcmp(token, "right") == 0) keys[key_count++] = RD_KEY_RIGHT;
        else if (strlen(token) == 1) {
            char c = token[0];
            if (c >= 'a' && c <= 'z') keys[key_count++] = (rd_key_code)(RD_KEY_A + (c - 'a'));
            else if (c >= 'A' && c <= 'Z') keys[key_count++] = (rd_key_code)(RD_KEY_A + (c - 'A'));
            else if (c >= '0' && c <= '9') keys[key_count++] = (rd_key_code)(RD_KEY_0 + (c - '0'));
        }
        token = strtok(NULL, "+");
    }

    if (key_count == 0) {
        *result = strdup("{\"error\":\"Invalid key\"}");
        return -1;
    }

    /* Press all keys down */
    rd_input_key_combo(sdk->config.injector, keys, key_count, 1);
    Sleep(10);
    /* Release in reverse order */
    rd_input_key_combo(sdk->config.injector, keys, key_count, 0);

    *result = strdup("{\"success\":true}");
    return 0;
}

static int tool_open_app(const char *args, char **result, [[maybe_unused]] void *user_data) {
    char app[256];
    if (json_get_string(args, "app", app, sizeof(app)) != 0) {
        *result = strdup("{\"error\":\"Missing app parameter\"}");
        return -1;
    }

    char args_str[512] = "";
    json_get_string(args, "args", args_str, sizeof(args_str));

    /* Use ShellExecute to open application */
    HINSTANCE hinst = ShellExecuteA(NULL, "open", app, args_str[0] ? args_str : NULL, NULL, SW_SHOWNORMAL);
    int success = (int)(intptr_t)hinst > 32;

    char *json = malloc(256);
    snprintf(json, 256, "{\"success\":%s,\"app\":\"%s\"}", success ? "true" : "false", app);
    *result = json;
    return success ? 0 : -1;
}

/* Keep the legacy reply limit. A truncated vsnprintf result is the required
 * length, not an offset that can be used for another write. */
typedef struct {
    char text[4096];
    size_t used;
} legacy_reply;

[[nodiscard]] static bool append_reply(legacy_reply *reply, const char *format, ...) {
    size_t room = sizeof(reply->text) - reply->used;
    va_list args;
    va_start(args, format);
    int count = vsnprintf(reply->text + reply->used, room, format, args);
    va_end(args);
    if (count < 0 || (size_t)count >= room) return false;
    reply->used += (size_t)count;
    return true;
}

static int tool_get_windows(const char *args, char **result, void *user_data) {
    (void)args; (void)user_data;
    rd_window_info windows[64];
    int count = rd_screen_analyze_get_windows(windows, 64);
    legacy_reply reply = {};
    if (!append_reply(&reply, "[\n")) return -1;
    for (int i = 0; i < count; ++i) {
        const rd_window_info *w = &windows[i];
        char title[2 * sizeof(w->title)], cls[2 * sizeof(w->class_name)];
        ai_json_escape(title, sizeof(title), w->title);
        ai_json_escape(cls, sizeof(cls), w->class_name);
        if (!append_reply(&reply,
            "%s    {\"pid\":%u,\"hwnd\":%u,\"title\":\"%s\",\"class\":\"%s\",\"rect\":[%d,%d,%d,%d],\"visible\":%s,\"foreground\":%s}",
            i ? ",\n" : "", w->pid, w->hwnd_value, title, cls, w->x, w->y, w->width, w->height,
            w->is_visible ? "true" : "false", w->is_foreground ? "true" : "false")) return -1;
    }
    if (!append_reply(&reply, "\n]")) return -1;
    *result = strdup(reply.text);
    return *result ? 0 : -1;
}

static int tool_get_processes(const char *args, char **result, void *user_data) {
    (void)args; (void)user_data;
    rd_process_info processes[64];
    int count = rd_screen_analyze_get_processes(processes, 64);
    legacy_reply reply = {};
    if (!append_reply(&reply, "[\n")) return -1;
    for (int i = 0; i < count; ++i) {
        const rd_process_info *p = &processes[i];
        char name[2 * sizeof(p->name)];
        ai_json_escape(name, sizeof(name), p->name);
        if (!append_reply(&reply,
            "%s    {\"pid\":%u,\"name\":\"%s\",\"handles\":%u,\"memory_kb\":%llu}",
            i ? ",\n" : "", p->pid, name, p->handle_count, (unsigned long long)p->working_set_kb)) return -1;
    }
    if (!append_reply(&reply, "\n]")) return -1;
    *result = strdup(reply.text);
    return *result ? 0 : -1;
}

static int tool_execute_command(const char *args, char **result, void *user_data) {
    (void)user_data;
    char cmd[1024];
    if (json_get_string(args, "command", cmd, sizeof(cmd)) != 0) {
        *result = strdup("{\"error\":\"Missing command parameter\"}");
        return -1;
    }

    /* Execute command and capture output */
    FILE *fp = _popen(cmd, "r");
    if (!fp) {
        *result = strdup("{\"error\":\"Failed to execute command\"}");
        return -1;
    }

    char output[4096] = {0};
    char buffer[256];
    size_t total = 0;
    while (fgets(buffer, sizeof(buffer), fp) && total < sizeof(output) - 1) {
        strcat(output, buffer);
        total += strlen(buffer);
    }
    _pclose(fp);

    /* Escape JSON */
    char *escaped = malloc(total * 2 + 1);
    char *dst = escaped;
    for (const char *src = output; *src; src++) {
        if (*src == '"') { *dst++ = '\\'; *dst++ = '"'; }
        else if (*src == '\\') { *dst++ = '\\'; *dst++ = '\\'; }
        else if (*src == '\n') { *dst++ = '\\'; *dst++ = 'n'; }
        else if (*src == '\r') { *dst++ = '\\'; *dst++ = 'r'; }
        else if (*src == '\t') { *dst++ = '\\'; *dst++ = 't'; }
        else { *dst++ = *src; }
    }
    *dst = '\0';

    char *json = malloc(total * 2 + 128);
    snprintf(json, total * 2 + 128, "{\"output\":\"%s\"}", escaped);
    free(escaped);
    *result = json;
    return 0;
}

static int tool_read_file(const char *args, char **result, void *user_data) {
    (void)user_data;
    char path[512];
    if (json_get_string(args, "path", path, sizeof(path)) != 0) {
        *result = strdup("{\"error\":\"Missing path parameter\"}");
        return -1;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        *result = strdup("{\"error\":\"File not found\"}");
        return -1;
    }

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (size > 1024 * 1024) {  /* Limit to 1MB */
        fclose(fp);
        *result = strdup("{\"error\":\"File too large\"}");
        return -1;
    }

    char *content = malloc(size + 1);
    fread(content, 1, size, fp);
    content[size] = '\0';
    fclose(fp);

    /* Escape for JSON */
    char *escaped = malloc(size * 2 + 1);
    char *dst = escaped;
    for (char *src = content; *src; src++) {
        if (*src == '"') { *dst++ = '\\'; *dst++ = '"'; }
        else if (*src == '\\') { *dst++ = '\\'; *dst++ = '\\'; }
        else if (*src == '\n') { *dst++ = '\\'; *dst++ = 'n'; }
        else if (*src == '\r') { *dst++ = '\\'; *dst++ = 'r'; }
        else if (*src == '\t') { *dst++ = '\\'; *dst++ = 't'; }
        else { *dst++ = *src; }
    }
    *dst = '\0';
    free(content);

    char *json = malloc(size * 2 + 128);
    snprintf(json, size * 2 + 128, "{\"content\":\"%s\",\"size\":%ld}", escaped, size);
    free(escaped);
    *result = json;
    return 0;
}

static int tool_write_file(const char *args, char **result, void *user_data) {
    (void)user_data;
    char path[512];
    if (json_get_string(args, "path", path, sizeof(path)) != 0) {
        *result = strdup("{\"error\":\"Missing path parameter\"}");
        return -1;
    }

    char content[1024 * 1024];
    if (json_get_string(args, "content", content, sizeof(content)) != 0) {
        *result = strdup("{\"error\":\"Missing content parameter\"}");
        return -1;
    }

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        *result = strdup("{\"error\":\"Failed to open file for writing\"}");
        return -1;
    }

    fwrite(content, 1, strlen(content), fp);
    fclose(fp);

    *result = strdup("{\"success\":true}");
    return 0;
}

static int tool_list_dir(const char *args, char **result, void *user_data) {
    (void)user_data;
    char path[512] = ".";
    json_get_string(args, "path", path, sizeof(path));

    WIN32_FIND_DATAA findData;
    char searchPath[sizeof(path) + 2];
    snprintf(searchPath, sizeof(searchPath), "%s\\*", path);

    HANDLE hFind = FindFirstFileA(searchPath, &findData);
    if (hFind == INVALID_HANDLE_VALUE) {
        *result = strdup("{\"error\":\"Directory not found\"}");
        return -1;
    }

    legacy_reply reply = {};
    bool ok = append_reply(&reply, "{\"files\":[");
    bool first = true;
    do {
        if (!strcmp(findData.cFileName, ".") || !strcmp(findData.cFileName, "..")) continue;
        char name[2 * sizeof(findData.cFileName)];
        ai_json_escape(name, sizeof(name), findData.cFileName);
        SYSTEMTIME modified = {};
        const unsigned long long bytes = ((unsigned long long)findData.nFileSizeHigh << 32)
                                      | findData.nFileSizeLow;
        if (!FileTimeToSystemTime(&findData.ftLastWriteTime, &modified) ||
            !append_reply(&reply, "%s{\"name\":\"%s\",\"size\":%llu,\"is_dir\":%s,\"modified\":\"%04u-%02u-%02u\"}",
                          first ? "" : ",", name, bytes,
                          (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? "true" : "false",
                          (unsigned)modified.wYear, (unsigned)modified.wMonth, (unsigned)modified.wDay)) {
            ok = false;
            break;
        }
        first = false;
    } while (FindNextFileA(hFind, &findData));

    FindClose(hFind);
    if (!ok || !append_reply(&reply, "]}")) return -1;
    *result = strdup(reply.text);
    return *result ? 0 : -1;
}

static int tool_screenshot(const char *args, char **result, void *user_data) {
    rd_ai_sdk *sdk = (rd_ai_sdk *)user_data;
    if (!sdk->config.capture) {
        *result = strdup("{\"error\":\"Screen capture not available\"}");
        return -1;
    }

    char path[512] = "screenshot.png";
    json_get_string(args, "path", path, sizeof(path));

    rd_frame_info info;
    size_t buffer_size = 1920 * 1080 * 4;
    uint8_t *buffer = malloc(buffer_size);

    int ret = rd_screen_capture_frame(sdk->config.capture, &info, buffer, buffer_size);
    if (ret != 0) {
        free(buffer);
        *result = strdup("{\"error\":\"Failed to capture screen\"}");
        return -1;
    }

    /* Save as BMP for simplicity */
    BITMAPFILEHEADER bfh = {0};
    BITMAPINFOHEADER bih = {0};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(bfh) + sizeof(bih);
    bih.biSize = sizeof(bih);
    bih.biWidth = info.width;
    bih.biHeight = -info.height;  /* Top-down */
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = info.width * info.height * 4;
    bfh.bfSize = bfh.bfOffBits + bih.biSizeImage;

    FILE *fp = fopen(path, "wb");
    if (fp) {
        fwrite(&bfh, 1, sizeof(bfh), fp);
        fwrite(&bih, 1, sizeof(bih), fp);
        fwrite(buffer, 1, bih.biSizeImage, fp);
        fclose(fp);
    }

    free(buffer);

    char *json = malloc(512);
    snprintf(json, 512, "{\"success\":true,\"path\":\"%s\",\"width\":%u,\"height\":%u}", path, info.width, info.height);
    *result = json;
    return fp ? 0 : -1;
}

static int tool_get_clipboard(const char *args, char **result, void *user_data) {
    (void)args; (void)user_data;
    if (!OpenClipboard(NULL)) {
        *result = strdup("{\"error\":\"Cannot open clipboard\"}");
        return -1;
    }

    HANDLE hData = GetClipboardData(CF_TEXT);
    char *text = "";
    if (hData) {
        text = (char *)GlobalLock(hData);
    }

    char *json = malloc(strlen(text) * 2 + 128);
    char *p = json;
    p += sprintf(p, "{\"text\":\"");

    for (const char *src = text; *src; src++) {
        if (*src == '"') { *p++ = '\\'; *p++ = '"'; }
        else if (*src == '\\') { *p++ = '\\'; *p++ = '\\'; }
        else if (*src == '\n') { *p++ = '\\'; *p++ = 'n'; }
        else if (*src == '\r') { *p++ = '\\'; *p++ = 'r'; }
        else if (*src == '\t') { *p++ = '\\'; *p++ = 't'; }
        else { *p++ = *src; }
    }

    sprintf(p, "\"}");
    if (hData) GlobalUnlock(hData);
    CloseClipboard();
    *result = json;
    return 0;
}

static int tool_set_clipboard(const char *args, char **result, void *user_data) {
    (void)user_data;
    char text[4096];
    if (json_get_string(args, "text", text, sizeof(text)) != 0) {
        *result = strdup("{\"error\":\"Missing text parameter\"}");
        return -1;
    }

    if (!OpenClipboard(NULL)) {
        *result = strdup("{\"error\":\"Cannot open clipboard\"}");
        return -1;
    }

    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, strlen(text) + 1);
    if (hMem) {
        char *p = GlobalLock(hMem);
        strcpy(p, text);
        GlobalUnlock(hMem);
        SetClipboardData(CF_TEXT, hMem);
    }
    CloseClipboard();

    *result = strdup("{\"success\":true}");
    return 0;
}

static int tool_wait(const char *args, char **result, [[maybe_unused]] void *user_data) {
    int ms = 1000;
    json_get_int(args, "ms", &ms);
    Sleep(ms);
    *result = strdup("{\"success\":true}");
    return 0;
}

static int tool_find_image(const char *args, char **result, void *user_data) {
    (void)args; (void)user_data;
    *result = strdup("{\"found\":false,\"x\":0,\"y\":0}");
    return 0;
}

static int tool_ocr(const char *args, char **result, void *user_data) {
    (void)user_data;

    rd_analyze_region region = {0};
    int has_region = 0;
    int x = -1, y = -1, w = -1, h = -1;
    json_get_int(args, "x", &x);
    json_get_int(args, "y", &y);
    json_get_int(args, "width", &w);
    json_get_int(args, "height", &h);
    if (w > 0 && h > 0) {
        region.x = x; region.y = y;
        region.width = w; region.height = h;
        has_region = 1;
    }

    rd_ocr_result ocr = {0};
    if (rd_screen_analyze_ocr(has_region ? &region : NULL, NULL, &ocr, 5000) != 0 ||
        !ocr.full_text) {
        rd_screen_analyze_ocr_result_free(&ocr);
        *result = strdup("{\"error\":\"OCR failed\"}");
        return -1;
    }

    char escaped[8192] = {0};
    ai_json_escape(escaped, sizeof(escaped), ocr.full_text);

    char *json = malloc(strlen(escaped) + 64);
    snprintf(json, strlen(escaped) + 64,
             "{\"text\":\"%s\",\"line_count\":%d}", escaped, ocr.line_count);

    rd_screen_analyze_ocr_result_free(&ocr);
    *result = json;
    return 0;
}

static int tool_ui_tree(const char *args, char **result, void *user_data) {
    (void)args; (void)user_data;

    rd_ui_element elements[64];
    int count = rd_screen_analyze_get_ui_tree(elements, 64, 3);

    if (count <= 0) {
        *result = strdup("{\"elements\":[]}");
        return 0;
    }

    char *json = malloc((size_t)count * 512 + 32);
    char *p = json;
    p += sprintf(p, "{\"elements\":[");
    for (int i = 0; i < count; i++) {
        char name_e[512] = {0};
        char cls_e[256] = {0};
        ai_json_escape(name_e, sizeof(name_e), elements[i].name);
        ai_json_escape(cls_e, sizeof(cls_e), elements[i].class_name);
        p += sprintf(p, "%s{\"name\":\"%s\",\"class\":\"%s\",\"type\":\"%s\","
                     "\"rect\":[%d,%d,%d,%d],\"enabled\":%s,\"visible\":%s,"
                     "\"children\":%d}",
                     i ? "," : "",
                     name_e, cls_e, elements[i].control_type,
                     elements[i].x, elements[i].y,
                     elements[i].width, elements[i].height,
                     elements[i].is_enabled ? "true" : "false",
                     elements[i].is_visible ? "true" : "false",
                     elements[i].child_count);
    }
    p += sprintf(p, "]}");

    *result = json;
    return 0;
}

/* Default tool definitions */
static const rd_ai_param_def view_screen_params[] = {
    {"region", "Screen region to capture (x,y,width,height)", RD_AI_PARAM_OBJECT, 0, "null", NULL, 0, 0}
};

static const rd_ai_param_def move_mouse_params[] = {
    {"x", "X coordinate", RD_AI_PARAM_INTEGER, 1, NULL, NULL, 0, 7680},
    {"y", "Y coordinate", RD_AI_PARAM_INTEGER, 1, NULL, NULL, 0, 4320},
    {"absolute", "Use absolute coordinates", RD_AI_PARAM_BOOLEAN, 0, "true", NULL, 0, 0}
};

static const rd_ai_param_def click_params[] = {
    {"x", "X coordinate (optional)", RD_AI_PARAM_INTEGER, 0, NULL, NULL, 0, 7680},
    {"y", "Y coordinate (optional)", RD_AI_PARAM_INTEGER, 0, NULL, NULL, 0, 4320},
    {"button", "Mouse button", RD_AI_PARAM_STRING, 0, "\"left\"", "left,right,middle", 0, 0},
    {"count", "Click count", RD_AI_PARAM_INTEGER, 0, "1", NULL, 1, 10}
};

static const rd_ai_param_def type_text_params[] = {
    {"text", "Text to type", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def press_key_params[] = {
    {"key", "Key or combination (e.g., ctrl+c, enter, alt+tab)", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def open_app_params[] = {
    {"app", "Application path or name", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0},
    {"args", "Command line arguments", RD_AI_PARAM_STRING, 0, "\"\"", NULL, 0, 0}
};

static const rd_ai_param_def execute_command_params[] = {
    {"command", "Command to execute", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def read_file_params[] = {
    {"path", "File path", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def write_file_params[] = {
    {"path", "File path", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0},
    {"content", "File content", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def list_dir_params[] = {
    {"path", "Directory path", RD_AI_PARAM_STRING, 0, "\".\"", NULL, 0, 0}
};

static const rd_ai_param_def screenshot_params[] = {
    {"path", "Output file path", RD_AI_PARAM_STRING, 0, "\"screenshot.bmp\"", NULL, 0, 0}
};

static const rd_ai_param_def set_clipboard_params[] = {
    {"text", "Text to set", RD_AI_PARAM_STRING, 1, NULL, NULL, 0, 0}
};

static const rd_ai_param_def wait_params[] = {
    {"ms", "Milliseconds to wait", RD_AI_PARAM_INTEGER, 0, "1000", NULL, 0, 60000}
};

static const rd_ai_tool_def default_tools[] = {
    {RD_AI_TOOL_VIEW_SCREEN, "view_screen", "Capture current screen", view_screen_params, 1, "{\"width\":0,\"height\":0,\"format\":\"bgra32\",\"timestamp\":0,\"frame_number\":0,\"data_size\":0}"},
    {RD_AI_TOOL_MOVE_MOUSE, "move_mouse", "Move mouse to coordinates", move_mouse_params, 3, "{\"success\":true}"},
    {RD_AI_TOOL_CLICK, "click", "Click at position", click_params, 4, "{\"success\":true}"},
    {RD_AI_TOOL_TYPE_TEXT, "type_text", "Type text", type_text_params, 1, "{\"success\":true}"},
    {RD_AI_TOOL_PRESS_KEY, "press_key", "Press key combination", press_key_params, 1, "{\"success\":true}"},
    {RD_AI_TOOL_OPEN_APP, "open_app", "Open application", open_app_params, 2, "{\"success\":true,\"app\":\"\"}"},
    {RD_AI_TOOL_GET_WINDOWS, "get_windows", "List open windows", NULL, 0, "{\"windows\":[]}"},
    {RD_AI_TOOL_GET_PROCESSES, "get_processes", "List running processes", NULL, 0, "{\"processes\":[]}"},
    {RD_AI_TOOL_EXECUTE_COMMAND, "execute_command", "Execute shell command", execute_command_params, 1, "{\"output\":\"\"}"},
    {RD_AI_TOOL_READ_FILE, "read_file", "Read file contents", read_file_params, 1, "{\"content\":\"\",\"size\":0}"},
    {RD_AI_TOOL_WRITE_FILE, "write_file", "Write file contents", write_file_params, 2, "{\"success\":true}"},
    {RD_AI_TOOL_LIST_DIR, "list_dir", "List directory contents", list_dir_params, 1, "{\"files\":[]}"},
    {RD_AI_TOOL_SCREENSHOT, "screenshot", "Take screenshot to file", screenshot_params, 1, "{\"success\":true,\"path\":\"\",\"width\":0,\"height\":0}"},
    {RD_AI_TOOL_GET_CLIPBOARD, "get_clipboard", "Get clipboard content", NULL, 0, "{\"text\":\"\"}"},
    {RD_AI_TOOL_SET_CLIPBOARD, "set_clipboard", "Set clipboard content", set_clipboard_params, 1, "{\"success\":true}"},
    {RD_AI_TOOL_WAIT, "wait", "Wait for specified time", wait_params, 1, "{\"success\":true}"},
    {RD_AI_TOOL_FIND_IMAGE, "find_image", "Find image on screen", NULL, 0, "{\"found\":false,\"x\":0,\"y\":0}"},
    {RD_AI_TOOL_OCR, "ocr", "OCR text from screen region", NULL, 0, "{\"text\":\"\"}"},
    {RD_AI_TOOL_UI_TREE, "ui_tree", "Get UI element tree", NULL, 0, "{\"elements\":[]}"}
};

static const int default_tool_count = sizeof(default_tools) / sizeof(default_tools[0]);

/* Default tools schema JSON */
const char *RD_AI_DEFAULT_TOOLS_SCHEMA = "["
    "{\"name\":\"view_screen\",\"description\":\"Capture current screen\",\"parameters\":{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"object\",\"description\":\"Screen region to capture\"}}}},"
    "{\"name\":\"move_mouse\",\"description\":\"Move mouse to coordinates\",\"parameters\":{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"absolute\":{\"type\":\"boolean\"}}}},"
    "{\"name\":\"click\",\"description\":\"Click at position\",\"parameters\":{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"button\":{\"type\":\"string\"},\"count\":{\"type\":\"integer\"}}}},"
    "{\"name\":\"type_text\",\"description\":\"Type text\",\"parameters\":{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}}}},"
    "{\"name\":\"press_key\",\"description\":\"Press key combination\",\"parameters\":{\"type\":\"object\",\"properties\":{\"key\":{\"type\":\"string\"}}}},"
    "{\"name\":\"open_app\",\"description\":\"Open application\",\"parameters\":{\"type\":\"object\",\"properties\":{\"app\":{\"type\":\"string\"},\"args\":{\"type\":\"string\"}}}},"
    "{\"name\":\"get_windows\",\"description\":\"List open windows\",\"parameters\":{\"type\":\"object\"}},"
    "{\"name\":\"get_processes\",\"description\":\"List running processes\",\"parameters\":{\"type\":\"object\"}},"
    "{\"name\":\"execute_command\",\"description\":\"Execute shell command\",\"parameters\":{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\"}}}},"
    "{\"name\":\"read_file\",\"description\":\"Read file contents\",\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}},"
    "{\"name\":\"write_file\",\"description\":\"Write file contents\",\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"content\":{\"type\":\"string\"}}}},"
    "{\"name\":\"list_dir\",\"description\":\"List directory contents\",\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}},"
    "{\"name\":\"screenshot\",\"description\":\"Take screenshot to file\",\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}},"
    "{\"name\":\"get_clipboard\",\"description\":\"Get clipboard content\",\"parameters\":{\"type\":\"object\"}},"
    "{\"name\":\"set_clipboard\",\"description\":\"Set clipboard content\",\"parameters\":{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}}}},"
    "{\"name\":\"wait\",\"description\":\"Wait for specified time\",\"parameters\":{\"type\":\"object\",\"properties\":{\"ms\":{\"type\":\"integer\"}}}},"
    "{\"name\":\"find_image\",\"description\":\"Find image on screen\",\"parameters\":{\"type\":\"object\"}},"
    "{\"name\":\"ocr\",\"description\":\"OCR text from screen region\",\"parameters\":{\"type\":\"object\"}},"
    "{\"name\":\"ui_tree\",\"description\":\"Get UI element tree\",\"parameters\":{\"type\":\"object\"}}"
    "]";

/* Find handler for tool type */
static rd_ai_tool_handler *find_handler(rd_ai_sdk *sdk, rd_ai_tool_type type) {
    for (int i = 0; i < sdk->handler_count; i++) {
        if (sdk->handlers[i].type == type) return &sdk->handlers[i];
    }
    return NULL;
}

rd_ai_sdk *rd_ai_sdk_create(const rd_ai_sdk_config *config) {
    if (!config) return NULL;

    rd_ai_sdk *sdk = calloc(1, sizeof(rd_ai_sdk));
    if (!sdk) return NULL;

    sdk->config = *config;
    InitializeCriticalSection(&sdk->lock);

    /* Register default tools */
    for (int i = 0; i < default_tool_count; i++) {
        rd_ai_tool_handler handler = {0};
        handler.type = default_tools[i].type;
        handler.def = &default_tools[i];

        switch (default_tools[i].type) {
            case RD_AI_TOOL_VIEW_SCREEN: handler.handler = tool_view_screen; break;
            case RD_AI_TOOL_MOVE_MOUSE: handler.handler = tool_move_mouse; break;
            case RD_AI_TOOL_CLICK: handler.handler = tool_click; break;
            case RD_AI_TOOL_TYPE_TEXT: handler.handler = tool_type_text; break;
            case RD_AI_TOOL_PRESS_KEY: handler.handler = tool_press_key; break;
            case RD_AI_TOOL_OPEN_APP: handler.handler = tool_open_app; break;
            case RD_AI_TOOL_GET_WINDOWS: handler.handler = tool_get_windows; break;
            case RD_AI_TOOL_GET_PROCESSES: handler.handler = tool_get_processes; break;
            case RD_AI_TOOL_EXECUTE_COMMAND: handler.handler = tool_execute_command; break;
            case RD_AI_TOOL_READ_FILE: handler.handler = tool_read_file; break;
            case RD_AI_TOOL_WRITE_FILE: handler.handler = tool_write_file; break;
            case RD_AI_TOOL_LIST_DIR: handler.handler = tool_list_dir; break;
            case RD_AI_TOOL_SCREENSHOT: handler.handler = tool_screenshot; break;
            case RD_AI_TOOL_GET_CLIPBOARD: handler.handler = tool_get_clipboard; break;
            case RD_AI_TOOL_SET_CLIPBOARD: handler.handler = tool_set_clipboard; break;
            case RD_AI_TOOL_WAIT: handler.handler = tool_wait; break;
            case RD_AI_TOOL_FIND_IMAGE: handler.handler = tool_find_image; break;
            case RD_AI_TOOL_OCR: handler.handler = tool_ocr; break;
            case RD_AI_TOOL_UI_TREE: handler.handler = tool_ui_tree; break;
            default: continue;
        }
        handler.user_data = sdk;

        if (sdk->handler_count >= sdk->handler_capacity) {
            int new_cap = sdk->handler_capacity ? sdk->handler_capacity * 2 : 32;
            rd_ai_tool_handler *new_handlers = realloc(sdk->handlers, new_cap * sizeof(rd_ai_tool_handler));
            if (!new_handlers) continue;
            sdk->handlers = new_handlers;
            sdk->handler_capacity = new_cap;
        }
        sdk->handlers[sdk->handler_count++] = handler;
    }

    /* Build tools schema */
    sdk->tools_schema = strdup(RD_AI_DEFAULT_TOOLS_SCHEMA);

    return sdk;
}

void rd_ai_sdk_destroy(rd_ai_sdk *sdk) {
    if (!sdk) return;
    DeleteCriticalSection(&sdk->lock);
    free(sdk->handlers);
    free(sdk->tools_schema);
    free(sdk);
}

const char *rd_ai_sdk_get_tools_schema(rd_ai_sdk *sdk) {
    return sdk ? sdk->tools_schema : RD_AI_DEFAULT_TOOLS_SCHEMA;
}

int rd_ai_sdk_execute_tool(rd_ai_sdk *sdk, const rd_ai_tool_call *call, rd_ai_tool_result *result) {
    if (!sdk || !call || !result) return -1;

    uint64_t start = get_timestamp_us();

    /* Request confirmation if required */
    if (sdk->config.require_confirmation) {
        rd_ai_confirmation confirm = rd_ai_sdk_request_confirmation(sdk, call);
        if (confirm == RD_AI_CONFIRM_DENY) {
            result->success = 0;
            result->error = strdup("User denied action");
            result->execution_time_us = get_timestamp_us() - start;
            return -1;
        }
    }

    /* Call tool handler */
    rd_ai_tool_handler *handler = find_handler(sdk, call->type);
    if (!handler || !handler->handler) {
        result->success = 0;
        result->error = strdup("Tool not found");
        result->execution_time_us = get_timestamp_us() - start;
        return -1;
    }

    if (sdk->config.on_tool_call) {
        sdk->config.on_tool_call(call, sdk->config.user_data);
    }

    char *tool_result = NULL;
    int ret = handler->handler(call->arguments, &tool_result, handler->user_data);

    strcpy(result->call_id, call->id);
    result->success = (ret == 0);
    result->result = tool_result ? tool_result : strdup("{}");
    result->error = (ret != 0) ? strdup("Tool execution failed") : NULL;
    result->execution_time_us = get_timestamp_us() - start;

    if (sdk->config.on_tool_result) {
        sdk->config.on_tool_result(result, sdk->config.user_data);
    }

    return ret;
}

int rd_ai_sdk_execute_batch(rd_ai_sdk *sdk, const rd_ai_tool_call *calls, int count, rd_ai_tool_result *results) {
    if (!sdk || !calls || !results || count <= 0) return -1;

    int failed = 0;
    for (int i = 0; i < count; i++) {
        if (rd_ai_sdk_execute_tool(sdk, &calls[i], &results[i]) != 0) {
            failed++;
        }
    }
    return failed == 0 ? 0 : -1;
}

int rd_ai_sdk_register_tool(rd_ai_sdk *sdk, const rd_ai_tool_def *def,
                             int (*handler)(const char *args, char **result, void *user_data),
                             void *user_data) {
    if (!sdk || !def || !handler) return -1;

    EnterCriticalSection(&sdk->lock);

    /* Check if already registered */
    rd_ai_tool_handler *existing = find_handler(sdk, def->type);
    if (existing) {
        existing->handler = handler;
        existing->def = def;
        existing->user_data = user_data;
        LeaveCriticalSection(&sdk->lock);
        return 0;
    }

    /* Add new handler */
    if (sdk->handler_count >= sdk->handler_capacity) {
        int new_cap = sdk->handler_capacity ? sdk->handler_capacity * 2 : 32;
        rd_ai_tool_handler *new_handlers = realloc(sdk->handlers, new_cap * sizeof(rd_ai_tool_handler));
        if (!new_handlers) {
            LeaveCriticalSection(&sdk->lock);
            return -1;
        }
        sdk->handlers = new_handlers;
        sdk->handler_capacity = new_cap;
    }

    rd_ai_tool_handler *h = &sdk->handlers[sdk->handler_count++];
    h->type = def->type;
    h->def = def;
    h->handler = handler;
    h->user_data = user_data;

    LeaveCriticalSection(&sdk->lock);
    return 0;
}

int rd_ai_sdk_unregister_tool(rd_ai_sdk *sdk, rd_ai_tool_type type) {
    if (!sdk) return -1;

    EnterCriticalSection(&sdk->lock);

    for (int i = 0; i < sdk->handler_count; i++) {
        if (sdk->handlers[i].type == type) {
            memmove(&sdk->handlers[i], &sdk->handlers[i + 1],
                    (sdk->handler_count - i - 1) * sizeof(rd_ai_tool_handler));
            sdk->handler_count--;
            LeaveCriticalSection(&sdk->lock);
            return 0;
        }
    }

    LeaveCriticalSection(&sdk->lock);
    return -1;
}

int rd_ai_sdk_parse_natural_language(rd_ai_sdk *sdk, const char *text, rd_ai_nl_result *result) {
    if (!sdk || !text || !result) return -1;

    result->tool_count = 0;
    result->calls = NULL;
    result->explanation = NULL;

    /* Run the natural-language parser (heuristics, with optional LLM hook) */
    rd_nl_parser_config config = {0};
    config.sdk = sdk;
    rd_nl_parser *parser = rd_nl_parser_create(&config);
    if (!parser) {
        result->explanation = strdup("Failed to create natural language parser");
        return -1;
    }

    rd_parse_request req = {0};
    req.user_input = text;
    req.safety_level = 50;
    req.allow_side_effects = 1;

    rd_parsed_action action;
    memset(&action, 0, sizeof(action));
    int rc = rd_nl_parser_parse(parser, &req, &action);

    if (rc == 0) {
        result->tool_count = action.tool_call_count;
        result->calls = action.tool_calls;
        result->explanation = action.explanation;
        action.tool_calls = NULL;
        action.explanation = NULL;
        action.tool_call_count = 0;
        free(action.confirmation_prompt);
    } else {
        result->explanation = strdup("Failed to parse natural language request");
    }

    rd_nl_parser_destroy(parser);
    return rc;
}

void rd_ai_nl_result_free(rd_ai_nl_result *result) {
    if (!result) return;
    for (int i = 0; i < result->tool_count; i++) {
        free(result->calls[i].arguments);
    }
    free(result->calls);
    free(result->explanation);
    memset(result, 0, sizeof(*result));
}

int rd_ai_sdk_analyze_screen(rd_ai_sdk *sdk, rd_ai_screen_analysis *analysis) {
    if (!sdk || !analysis) return -1;

    memset(analysis, 0, sizeof(*analysis));
    analysis->timestamp_us = get_timestamp_us();

    /* Build a full screen summary (window title, OCR text, UI tree, windows) */
    rd_screen_summary sum;
    memset(&sum, 0, sizeof(sum));
    if (rd_screen_analyze_summary(NULL, &sum) != 0) {
        analysis->text_content = strdup("");
        analysis->ui_elements = strdup("[]");
        analysis->window_title = strdup("Unknown");
        analysis->has_changes = 0;
        rd_screen_analyze_summary_free(&sum);
        return 0;
    }

    analysis->text_content = sum.ocr_text ? sum.ocr_text : strdup("");
    sum.ocr_text = NULL;
    analysis->ui_elements = sum.ui_elements_json ? sum.ui_elements_json : strdup("[]");
    sum.ui_elements_json = NULL;
    analysis->window_title = sum.active_title ? sum.active_title : strdup("Unknown");
    sum.active_title = NULL;
    analysis->has_changes = 0;
    analysis->timestamp_us = sum.timestamp_us > 0 ? sum.timestamp_us : get_timestamp_us();

    rd_screen_analyze_summary_free(&sum);
    return 0;
}

void rd_ai_screen_analysis_free(rd_ai_screen_analysis *analysis) {
    if (!analysis) return;
    free(analysis->text_content);
    free(analysis->ui_elements);
    free(analysis->window_title);
    memset(analysis, 0, sizeof(*analysis));
}

int rd_ai_sdk_wait_for_screen(rd_ai_sdk *sdk, const char *condition_json, int timeout_ms) {
    (void)sdk; (void)condition_json; (void)timeout_ms;
    /* Would implement screen change detection */
    return -1;
}

rd_ai_confirmation rd_ai_sdk_request_confirmation(rd_ai_sdk *sdk, const rd_ai_tool_call *call) {
    (void)sdk; (void)call;
    /* In production, would show UI prompt */
    return RD_AI_CONFIRM_ALLOW;
}

rd_ai_session *rd_ai_session_create(rd_ai_sdk *sdk) {
    if (!sdk) return NULL;

    rd_ai_session *session = calloc(1, sizeof(rd_ai_session));
    if (!session) return NULL;

    generate_id(session->id, sizeof(session->id));
    session->created_at = get_timestamp_us();
    session->last_activity = session->created_at;
    session->tool_call_count = 0;
    session->context = strdup("[]");

    return session;
}

void rd_ai_session_destroy(rd_ai_session *session) {
    if (!session) return;
    free(session->context);
    free(session);
}

int rd_ai_session_get_info(rd_ai_session *session, char *buffer, size_t size) {
    if (!session || !buffer) return -1;

    snprintf(buffer, size,
        "{\"id\":\"%s\",\"created_at\":%llu,\"last_activity\":%llu,\"tool_call_count\":%d}",
        session->id, session->created_at, session->last_activity, session->tool_call_count);
    return 0;
}
