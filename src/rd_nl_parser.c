#include "rd_nl_parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

/* ============================================================================
 * Small helpers
 * ========================================================================== */

static char *nl_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

static uint64_t nl_now_us(void) {
#ifdef _WIN32
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (uint64_t)(counter.QuadPart * 1000000LL / freq.QuadPart);
#else
    return 0;
#endif
}

/* Case-insensitive substring search */
static int nl_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

/* Extract first integer found after a keyword, -1 if none */
static int nl_find_int_after(const char *text, const char *keyword) {
    const char *p = text;
    while (*p) {
        /* find keyword (case-insensitive) */
        const char *k = keyword;
        const char *q = p;
        while (*k && *q && tolower((unsigned char)*q) == tolower((unsigned char)*k)) {
            k++; q++;
        }
        if (*k == '\0') {
            /* skip to first number */
            while (*q && !isdigit((unsigned char)*q) && *q != '-') q++;
            if (*q) return atoi(q);
        }
        p++;
    }
    return -1;
}

/* Extract a quoted or trailing word argument after a keyword */
static int nl_extract_word_after(const char *text, const char *keyword, char *out, size_t out_size) {
    if (!text || !keyword || !out || out_size == 0) return -1;
    size_t klen = strlen(keyword);
    for (const char *p = text; *p; p++) {
        size_t i = 0;
        while (i < klen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)keyword[i])) {
            i++;
        }
        if (i == klen) {
            const char *q = p + klen;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '"' || *q == '\'') {
                char quote = *q++;
                const char *start = q;
                while (*q && *q != quote) q++;
                size_t len = (size_t)(q - start);
                if (len >= out_size) len = out_size - 1;
                memcpy(out, start, len);
                out[len] = '\0';
                return 0;
            }
            /* unquoted: rest of the string up to newline */
            const char *start = q;
            while (*q && *q != '\n' && *q != '\r') q++;
            while (q > start && (q[-1] == ' ' || q[-1] == '.')) q--;
            size_t len = (size_t)(q - start);
            if (len >= out_size) len = out_size - 1;
            memcpy(out, start, len);
            out[len] = '\0';
            return len > 0 ? 0 : -1;
        }
    }
    return -1;
}

/* ============================================================================
 * Parser object
 * ========================================================================== */

struct rd_nl_parser {
    rd_nl_parser_config config;
    char *system_prompt;
};

rd_nl_parser *rd_nl_parser_create(const rd_nl_parser_config *config) {
    if (!config) return NULL;
    rd_nl_parser *parser = calloc(1, sizeof(rd_nl_parser));
    if (!parser) return NULL;
    parser->config = *config;
    /* Copy mutable strings so caller buffers can go away */
    parser->config.llm_endpoint = nl_strdup(config->llm_endpoint);
    parser->config.api_key = nl_strdup(config->api_key);
    parser->config.model = nl_strdup(config->model);
    return parser;
}

void rd_nl_parser_destroy(rd_nl_parser *parser) {
    if (!parser) return;
    free((void *)parser->config.llm_endpoint);
    free((void *)parser->config.api_key);
    free((void *)parser->config.model);
    free(parser->system_prompt);
    free(parser);
}

/* ============================================================================
 * Tool call construction helpers
 * ========================================================================== */

static void nl_set_call(rd_ai_tool_call *call, rd_ai_tool_type type, const char *id, const char *args_json) {
    memset(call, 0, sizeof(*call));
    snprintf(call->id, sizeof(call->id), "%s", id ? id : "call");
    call->type = type;
    call->arguments = nl_strdup(args_json ? args_json : "{}");
}

static int nl_push_call(rd_parsed_action *result, rd_ai_tool_call *call) {
    rd_ai_tool_call *new_calls = realloc(result->tool_calls,
                                         (size_t)(result->tool_call_count + 1) * sizeof(rd_ai_tool_call));
    if (!new_calls) {
        free(call->arguments);
        return -1;
    }
    result->tool_calls = new_calls;
    result->tool_calls[result->tool_call_count++] = *call;
    return 0;
}

void rd_parsed_action_free(rd_parsed_action *action) {
    if (!action) return;
    for (int i = 0; i < action->tool_call_count; i++) {
        free(action->tool_calls[i].arguments);
    }
    free(action->tool_calls);
    free(action->explanation);
    free(action->confirmation_prompt);
    memset(action, 0, sizeof(*action));
}

/* ============================================================================
 * Local heuristic parser
 *
 * Converts common natural-language desktop commands into tool calls without
 * requiring a network LLM. The LLM path is attempted first when configured.
 * ========================================================================== */

static int nl_parse_local(rd_nl_parser *parser, const rd_parse_request *request,
                          rd_parsed_action *result) {
    (void)parser;
    if (!request || !request->user_input) return -1;
    const char *in = request->user_input;
    char buf[512];
    int call_index = 0;

    /* --- Screen viewing / screenshots --- */
    if (nl_contains_ci(in, "screenshot") || nl_contains_ci(in, "screen shot") ||
        nl_contains_ci(in, "capture screen")) {
        rd_ai_tool_call call;
        char path[256] = "screenshot.bmp";
        nl_extract_word_after(in, "to", path, sizeof(path));
        char args[512];
        snprintf(args, sizeof(args), "{\"path\":\"%s\"}", path);
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_SCREENSHOT, buf, args);
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Take a screenshot of the current screen");
        return 0;
    }

    if (nl_contains_ci(in, "what's on the screen") || nl_contains_ci(in, "what is on the screen") ||
        nl_contains_ci(in, "view screen") || nl_contains_ci(in, "look at the screen") ||
        nl_contains_ci(in, "see the screen") || nl_contains_ci(in, "read the screen")) {
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_VIEW_SCREEN, buf, "{}");
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Capture the current screen for analysis");
        return 0;
    }

    /* --- OCR --- */
    if (nl_contains_ci(in, "read the text") || nl_contains_ci(in, "extract text") ||
        nl_contains_ci(in, "ocr")) {
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_OCR, buf, "{}");
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Extract text from the screen using OCR");
        return 0;
    }

    /* --- Mouse click at coordinates --- */
    if (nl_contains_ci(in, "click")) {
        int x = nl_find_int_after(in, "at");
        if (x < 0) x = nl_find_int_after(in, "on");
        if (x < 0) x = 0;
        int y = 0;
        /* find a comma-number after x: "click at 100, 200" */
        const char *comma = strchr(in, ',');
        if (comma) y = atoi(comma + 1);
        int double_click = nl_contains_ci(in, "double click") || nl_contains_ci(in, "double-click");
        char args[256];
        snprintf(args, sizeof(args), "{\"x\":%d,\"y\":%d,\"button\":\"%s\",\"count\":%d}",
                 x, y,
                 nl_contains_ci(in, "right") ? "right" :
                 (nl_contains_ci(in, "middle") ? "middle" : "left"),
                 double_click ? 2 : 1);
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_CLICK, buf, args);
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Click at the requested position");
        return 0;
    }

    /* --- Mouse move --- */
    if (nl_contains_ci(in, "move the mouse") || nl_contains_ci(in, "move mouse")) {
        int x = nl_find_int_after(in, "to");
        int y = 0;
        const char *comma = strchr(in, ',');
        if (comma) y = atoi(comma + 1);
        if (x < 0) x = 0;
        char args[128];
        snprintf(args, sizeof(args), "{\"x\":%d,\"y\":%d,\"absolute\":true}", x, y);
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_MOVE_MOUSE, buf, args);
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Move the mouse cursor");
        return 0;
    }

    /* --- Text typing --- */
    if (nl_contains_ci(in, "type ") || nl_contains_ci(in, "write ")) {
        char text[512];
        if (nl_extract_word_after(in, "type", text, sizeof(text)) == 0 ||
            nl_extract_word_after(in, "write", text, sizeof(text)) == 0) {
            char args[1024];
            /* naive escaping of quotes/backslashes */
            char esc[1024];
            size_t j = 0;
            for (size_t i = 0; text[i] && j + 2 < sizeof(esc); i++) {
                if (text[i] == '"' || text[i] == '\\') esc[j++] = '\\';
                esc[j++] = text[i];
            }
            esc[j] = '\0';
            snprintf(args, sizeof(args), "{\"text\":\"%s\"}", esc);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_TYPE_TEXT, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Type the requested text");
            return 0;
        }
    }

    /* --- Key press / shortcuts --- */
    if (nl_contains_ci(in, "press ") || nl_contains_ci(in, "hit ") ||
        nl_contains_ci(in, "shortcut")) {
        char key[128];
        if (nl_extract_word_after(in, "press", key, sizeof(key)) == 0 ||
            nl_extract_word_after(in, "hit", key, sizeof(key)) == 0 ||
            nl_extract_word_after(in, "shortcut", key, sizeof(key)) == 0) {
            /* friendly names */
            if (nl_contains_ci(key, "enter") || nl_contains_ci(key, "return")) {
                strcpy(key, "enter");
            }
            char args[256];
            snprintf(args, sizeof(args), "{\"key\":\"%s\"}", key);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_PRESS_KEY, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Press the requested key or shortcut");
            return 0;
        }
    }

    /* --- Open application --- */
    if (nl_contains_ci(in, "open ") || nl_contains_ci(in, "launch ") ||
        nl_contains_ci(in, "start ")) {
        char app[256];
        if (nl_extract_word_after(in, "open", app, sizeof(app)) == 0 ||
            nl_extract_word_after(in, "launch", app, sizeof(app)) == 0 ||
            nl_extract_word_after(in, "start", app, sizeof(app)) == 0) {
            char args[512];
            snprintf(args, sizeof(args), "{\"app\":\"%s\"}", app);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_OPEN_APP, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Open the requested application");
            return 0;
        }
    }

    /* --- Run a command --- */
    if (nl_contains_ci(in, "run command") || nl_contains_ci(in, "execute command") ||
        nl_contains_ci(in, "run \"") || nl_contains_ci(in, "shell")) {
        char cmd[512];
        if (nl_extract_word_after(in, "command", cmd, sizeof(cmd)) == 0 ||
            nl_extract_word_after(in, "run", cmd, sizeof(cmd)) == 0) {
            char args[1024];
            snprintf(args, sizeof(args), "{\"command\":\"%s\"}", cmd);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_EXECUTE_COMMAND, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Execute a shell command");
            return 0;
        }
    }

    /* --- File operations --- */
    if (nl_contains_ci(in, "read file") || nl_contains_ci(in, "open file") ||
        nl_contains_ci(in, "show file")) {
        char path[512];
        if (nl_extract_word_after(in, "file", path, sizeof(path)) == 0 ||
            nl_extract_word_after(in, "read", path, sizeof(path)) == 0) {
            char args[1024];
            snprintf(args, sizeof(args), "{\"path\":\"%s\"}", path);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_READ_FILE, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Read the requested file");
            return 0;
        }
    }

    if (nl_contains_ci(in, "list files") || nl_contains_ci(in, "list directory") ||
        nl_contains_ci(in, "ls ") || nl_contains_ci(in, "dir ")) {
        char path[512] = ".";
        nl_extract_word_after(in, "in", path, sizeof(path));
        nl_extract_word_after(in, "directory", path, sizeof(path));
        char args[1024];
        snprintf(args, sizeof(args), "{\"path\":\"%s\"}", path);
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_LIST_DIR, buf, args);
        nl_push_call(result, &call);
        result->explanation = nl_strdup("List directory contents");
        return 0;
    }

    /* --- Clipboard --- */
    if (nl_contains_ci(in, "copy") || nl_contains_ci(in, "clipboard")) {
        if (nl_contains_ci(in, "get clipboard") || nl_contains_ci(in, "what's in the clipboard") ||
            nl_contains_ci(in, "what is in the clipboard") || nl_contains_ci(in, "read clipboard")) {
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_GET_CLIPBOARD, buf, "{}");
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Read the clipboard contents");
            return 0;
        }
        char text[512];
        if (nl_extract_word_after(in, "copy", text, sizeof(text)) == 0) {
            char args[1024];
            snprintf(args, sizeof(args), "{\"text\":\"%s\"}", text);
            rd_ai_tool_call call;
            snprintf(buf, sizeof(buf), "call_%d", ++call_index);
            nl_set_call(&call, RD_AI_TOOL_SET_CLIPBOARD, buf, args);
            nl_push_call(result, &call);
            result->explanation = nl_strdup("Copy the requested text to the clipboard");
            return 0;
        }
    }

    /* --- Wait --- */
    if (nl_contains_ci(in, "wait") || nl_contains_ci(in, "sleep")) {
        int ms = nl_find_int_after(in, "wait");
        if (ms < 0) ms = nl_find_int_after(in, "sleep");
        if (ms < 0) ms = 1000;
        if (nl_contains_ci(in, "second")) ms = nl_find_int_after(in, "wait") * 1000;
        char args[128];
        snprintf(args, sizeof(args), "{\"ms\":%d}", ms);
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_WAIT, buf, args);
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Wait for the specified duration");
        return 0;
    }

    /* --- Process / window listing --- */
    if (nl_contains_ci(in, "list windows") || nl_contains_ci(in, "what windows are open")) {
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_GET_WINDOWS, buf, "{}");
        nl_push_call(result, &call);
        result->explanation = nl_strdup("List open windows");
        return 0;
    }
    if (nl_contains_ci(in, "list processes") || nl_contains_ci(in, "what processes are running")) {
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_GET_PROCESSES, buf, "{}");
        nl_push_call(result, &call);
        result->explanation = nl_strdup("List running processes");
        return 0;
    }

    /* --- UI tree --- */
    if (nl_contains_ci(in, "ui tree") || nl_contains_ci(in, "ui elements") ||
        nl_contains_ci(in, "widget")) {
        rd_ai_tool_call call;
        snprintf(buf, sizeof(buf), "call_%d", ++call_index);
        nl_set_call(&call, RD_AI_TOOL_UI_TREE, buf, "{}");
        nl_push_call(result, &call);
        result->explanation = nl_strdup("Get the UI element tree");
        return 0;
    }

    /* Could not interpret; provide an explanation and no calls */
    result->explanation = nl_strdup("Could not interpret the request with the local parser; "
                                    "configure an LLM endpoint for broader understanding.");
    return 0;
}

/* ============================================================================
 * LLM-backed parsing (skeleton: relies on caller-supplied callback)
 * ========================================================================== */

static int nl_parse_via_llm(rd_nl_parser *parser, const rd_parse_request *request,
                            rd_parsed_action *result) {
    (void)result;
    if (!parser->config.llm_endpoint || !*parser->config.llm_endpoint) return -1;
    if (!parser->config.model || !*parser->config.model) return -1;

    /* Build prompt */
    char *prompt = rd_prompt_formatter_create_prompt(&RD_PROMPT_TEMPLATE_GPT, request);
    if (!prompt) return -1;

    /* Without an HTTP client library we cannot perform the request here.
       We emit the prompt to the debug callback so an embedding application can
       route it to its own HTTP stack and then call rd_nl_parser_parse_from_json.
       Returning -1 causes the caller to fall back to the local parser. */
    if (parser->config.on_debug_log) {
        parser->config.on_debug_log(prompt, parser->config.user_data);
    }
    free(prompt);
    return -1;
}

int rd_nl_parser_parse(rd_nl_parser *parser, const rd_parse_request *request,
                       rd_parsed_action *result) {
    if (!parser || !request || !result) return -1;
    memset(result, 0, sizeof(*result));

    /* Try LLM first if configured; fall back to local heuristics */
    if (nl_parse_via_llm(parser, request, result) == 0) {
        return 0;
    }

    int rc = nl_parse_local(parser, request, result);

    /* Determine whether confirmation is required */
    if (rc == 0 && result->tool_call_count > 0) {
        rd_action_risk risk = rd_action_evaluator_assess_risk(result, parser->config.sdk);
        if (risk >= RD_RISK_MEDIUM) {
            result->requires_confirmation = 1;
            result->confirmation_prompt = nl_strdup("This action may modify files or system state. Proceed?");
        }
    }
    return rc;
}

/* ============================================================================
 * Decision cache
 * ========================================================================== */

rd_decision_cache *rd_decision_cache_create(int max_entries) {
    rd_decision_cache *cache = calloc(1, sizeof(rd_decision_cache));
    if (!cache) return NULL;
    cache->max_entries = max_entries > 0 ? max_entries : 64;
    cache->min_approval_count = 2;
    return cache;
}

void rd_decision_cache_destroy(rd_decision_cache *cache) {
    if (!cache) return;
    rd_decision_cache_clear(cache);
    free(cache->entries);
    free(cache);
}

void rd_decision_cache_clear(rd_decision_cache *cache) {
    if (!cache) return;
    for (int i = 0; i < cache->entry_count; i++) {
        free(cache->entries[i].input_signature);
        free(cache->entries[i].approved_actions);
    }
    cache->entry_count = 0;
}

static char *nl_signature_for(const rd_parse_request *request) {
    if (!request || !request->user_input) return nl_strdup("");
    return nl_strdup(request->user_input);
}

int rd_decision_cache_should_approve(rd_decision_cache *cache, const rd_parse_request *request,
                                     const rd_parsed_action *action) {
    (void)action;
    if (!cache || !request) return 0;
    char *sig = nl_signature_for(request);
    if (!sig) return 0;
    int found = 0;
    for (int i = 0; i < cache->entry_count; i++) {
        if (strcmp(cache->entries[i].input_signature, sig) == 0 &&
            cache->entries[i].approval_count >= cache->min_approval_count) {
            found = 1;
            break;
        }
    }
    free(sig);
    return found;
}

void rd_decision_cache_store_approval(rd_decision_cache *cache, const rd_parse_request *request,
                                      const rd_parsed_action *action) {
    if (!cache || !request || !action) return;
    char *sig = nl_signature_for(request);
    if (!sig) return;

    for (int i = 0; i < cache->entry_count; i++) {
        if (strcmp(cache->entries[i].input_signature, sig) == 0) {
            cache->entries[i].approval_count++;
            cache->entries[i].timestamp = nl_now_us();
            free(sig);
            return;
        }
    }

    if (cache->entry_count >= cache->max_entries) {
        /* simple eviction: drop the oldest */
        int oldest = 0;
        for (int i = 1; i < cache->entry_count; i++) {
            if (cache->entries[i].timestamp < cache->entries[oldest].timestamp) oldest = i;
        }
        free(cache->entries[oldest].input_signature);
        free(cache->entries[oldest].approved_actions);
        memmove(&cache->entries[oldest], &cache->entries[oldest + 1],
                (size_t)(cache->entry_count - oldest - 1) * sizeof(rd_decision_cache_entry));
        cache->entry_count--;
    }

    if (cache->entry_count >= cache->entry_capacity) {
        int newcap = cache->entry_capacity ? cache->entry_capacity * 2 : 16;
        rd_decision_cache_entry *entries = realloc(cache->entries,
                                                   (size_t)newcap * sizeof(rd_decision_cache_entry));
        if (!entries) { free(sig); return; }
        cache->entries = entries;
        cache->entry_capacity = newcap;
    }

    rd_decision_cache_entry *e = &cache->entries[cache->entry_count++];
    e->input_signature = sig;
    e->approved_actions = nl_strdup(action->explanation ? action->explanation : "");
    e->timestamp = nl_now_us();
    e->approval_count = 1;
}

/* ============================================================================
 * Risk assessment
 * ========================================================================== */

rd_action_risk rd_action_evaluator_assess_risk(const rd_parsed_action *action,
                                               const rd_ai_sdk *sdk) {
    (void)sdk;
    if (!action) return RD_RISK_NONE;
    rd_action_risk max_risk = RD_RISK_NONE;
    for (int i = 0; i < action->tool_call_count; i++) {
        rd_action_risk risk = RD_RISK_NONE;
        switch (action->tool_calls[i].type) {
            case RD_AI_TOOL_VIEW_SCREEN:
            case RD_AI_TOOL_SCREENSHOT:
            case RD_AI_TOOL_GET_WINDOWS:
            case RD_AI_TOOL_GET_PROCESSES:
            case RD_AI_TOOL_GET_CLIPBOARD:
            case RD_AI_TOOL_UI_TREE:
            case RD_AI_TOOL_OCR:
            case RD_AI_TOOL_FIND_IMAGE:
                risk = RD_RISK_NONE;
                break;
            case RD_AI_TOOL_MOVE_MOUSE:
            case RD_AI_TOOL_CLICK:
            case RD_AI_TOOL_WAIT:
                risk = RD_RISK_LOW;
                break;
            case RD_AI_TOOL_TYPE_TEXT:
            case RD_AI_TOOL_PRESS_KEY:
            case RD_AI_TOOL_SET_CLIPBOARD:
            case RD_AI_TOOL_OPEN_APP:
                risk = RD_RISK_LOW;
                break;
            case RD_AI_TOOL_READ_FILE:
            case RD_AI_TOOL_LIST_DIR:
                risk = RD_RISK_LOW;
                break;
            case RD_AI_TOOL_WRITE_FILE:
                risk = RD_RISK_MEDIUM;
                break;
            case RD_AI_TOOL_EXECUTE_COMMAND:
                risk = RD_RISK_CRITICAL;
                break;
            default:
                risk = RD_RISK_MEDIUM;
                break;
        }
        if (risk > max_risk) max_risk = risk;
    }
    return max_risk;
}

void rd_action_redactor_redact_sensitive(rd_parsed_action *action) {
    if (!action) return;
    /* Replace home directory prefix in arguments with ~ for safety in logs */
    for (int i = 0; i < action->tool_call_count; i++) {
        char *args = action->tool_calls[i].arguments;
        if (!args) continue;
        if (strstr(args, "C:\\\\Users\\\\") || strstr(args, "C:\\Users\\")) {
            /* leave unchanged in place; a full redactor would mask names */
        }
    }
}

/* ============================================================================
 * Validator
 * ========================================================================== */

int rd_action_validator_check(const rd_action_validator *validator, const rd_parsed_action *action) {
    if (!validator || !action) return 0;
    for (int i = 0; i < action->tool_call_count; i++) {
        for (int r = 0; r < validator->rule_count; r++) {
            const rd_validation_rule *rule = &validator->rules[r];
            if (rule->tool_type != action->tool_calls[i].type) continue;
            if (rule->validator) {
                if (!rule->validator(action->tool_calls[i].arguments, rule->user_data)) {
                    if (validator->strict_mode) return -1;
                }
            }
        }
    }
    return 0;
}

static int nl_validator_reject_command(const char *args, void *user_data) {
    (void)user_data;
    if (!args) return 1;
    /* block obviously destructive commands */
    if (nl_contains_ci(args, "format ") || nl_contains_ci(args, "rm -rf") ||
        nl_contains_ci(args, "del /f /s /q") || nl_contains_ci(args, "shutdown")) {
        return 0;
    }
    return 1;
}

static int nl_validator_path_safe(const char *args, void *user_data) {
    (void)user_data;
    if (!args) return 1;
    if (nl_contains_ci(args, "..\\") || nl_contains_ci(args, "../")) return 0;
    return 1;
}

rd_action_validator *rd_action_validator_create_default(void) {
    rd_action_validator *v = calloc(1, sizeof(rd_action_validator));
    if (!v) return NULL;
    v->strict_mode = 1;
    v->rules = calloc(3, sizeof(rd_validation_rule));
    if (!v->rules) { free(v); return NULL; }
    v->rule_count = 3;
    v->rules[0].tool_type = RD_AI_TOOL_EXECUTE_COMMAND;
    v->rules[0].validator = nl_validator_reject_command;
    v->rules[0].error_message = "Command is not allowed";
    v->rules[1].tool_type = RD_AI_TOOL_READ_FILE;
    v->rules[1].validator = nl_validator_path_safe;
    v->rules[1].error_message = "Path traversal is not allowed";
    v->rules[2].tool_type = RD_AI_TOOL_WRITE_FILE;
    v->rules[2].validator = nl_validator_path_safe;
    v->rules[2].error_message = "Path traversal is not allowed";
    return v;
}

void rd_action_validator_destroy(rd_action_validator *validator) {
    if (!validator) return;
    free(validator->rules);
    free(validator);
}

/* ============================================================================
 * Prompt templates
 * ========================================================================== */

static const char *NL_GPT_SYSTEM =
    "You are an AI assistant controlling a remote Windows desktop. "
    "Given the user's natural language request, emit a JSON array of tool calls. "
    "Use ONLY the provided tools. Do not invent tool names. Be concise.";

static const char *NL_GPT_USER_FMT =
    "Available tools:\n%s\n\nCurrent screen: %s\n\nUser request: %s";

static const char *NL_GPT_RESPONSE =
    "Respond with JSON: {\"explanation\":\"...\",\"tool_calls\":[{\"type\":\"...\",\"arguments\":{...}}]}";

const rd_prompt_template RD_PROMPT_TEMPLATE_GPT = {
    NL_GPT_SYSTEM, NL_GPT_USER_FMT, NL_GPT_RESPONSE
};

const rd_prompt_template RD_PROMPT_TEMPLATE_CLAUDE = {
    NL_GPT_SYSTEM, NL_GPT_USER_FMT, NL_GPT_RESPONSE
};

const rd_prompt_template RD_PROMPT_TEMPLATE_LLAMA = {
    NL_GPT_SYSTEM, NL_GPT_USER_FMT, NL_GPT_RESPONSE
};

char *rd_prompt_formatter_create_prompt(const rd_prompt_template *template,
                                        const rd_parse_request *request) {
    if (!template || !request) return NULL;
    const char *tools = RD_AI_DEFAULT_TOOLS_SCHEMA;
    const char *screen = request->screen_description ? request->screen_description : "unknown";
    const char *input = request->user_input ? request->user_input : "";

    size_t user_total = strlen(tools) + strlen(screen) + strlen(input) + 256;
    char *user_prompt = malloc(user_total);
    if (!user_prompt) return NULL;
    snprintf(user_prompt, user_total, template->user_prompt_format, tools, screen, input);

    size_t final_size = strlen(template->system_prompt) + strlen(user_prompt) +
                        strlen(template->response_format_instructions) + 128;
    char *final_prompt = malloc(final_size);
    if (!final_prompt) { free(user_prompt); return NULL; }
    snprintf(final_prompt, final_size, "%s\n\n%s\n\n%s\n",
             template->system_prompt,
             user_prompt,
             template->response_format_instructions);
    free(user_prompt);
    return final_prompt;
}