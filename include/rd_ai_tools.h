#ifndef RD_AI_TOOLS_H
#define RD_AI_TOOLS_H

#include <stdint.h>
#include <stddef.h>

#include "rd_ai.h"
#include "rd_input.h"
#include "rd_screen.h"
#include "rd_transport.h"

/* AI Tool types */
typedef enum rd_ai_tool_type {
    RD_AI_TOOL_VIEW_SCREEN = 0,      /* Capture current screen */
    RD_AI_TOOL_MOVE_MOUSE,           /* Move mouse to coordinates */
    RD_AI_TOOL_CLICK,                /* Click at position */
    RD_AI_TOOL_TYPE_TEXT,            /* Type text */
    RD_AI_TOOL_PRESS_KEY,            /* Press key combination */
    RD_AI_TOOL_OPEN_APP,             /* Open application */
    RD_AI_TOOL_GET_WINDOWS,          /* List open windows */
    RD_AI_TOOL_GET_PROCESSES,        /* List running processes */
    RD_AI_TOOL_EXECUTE_COMMAND,      /* Execute shell command */
    RD_AI_TOOL_READ_FILE,            /* Read file contents */
    RD_AI_TOOL_WRITE_FILE,           /* Write file contents */
    RD_AI_TOOL_LIST_DIR,             /* List directory contents */
    RD_AI_TOOL_SCREENSHOT,           /* Take screenshot to file */
    RD_AI_TOOL_GET_CLIPBOARD,        /* Get clipboard content */
    RD_AI_TOOL_SET_CLIPBOARD,        /* Set clipboard content */
    RD_AI_TOOL_WAIT,                 /* Wait for condition */
    RD_AI_TOOL_FIND_IMAGE,           /* Find image on screen */
    RD_AI_TOOL_OCR,                  /* OCR text from screen region */
    RD_AI_TOOL_UI_TREE,              /* Get UI element tree */
    RD_AI_TOOL_CUSTOM                /* Custom tool */
} rd_ai_tool_type;

/* Tool parameter types */
typedef enum rd_ai_param_type {
    RD_AI_PARAM_STRING = 0,
    RD_AI_PARAM_INTEGER,
    RD_AI_PARAM_NUMBER,
    RD_AI_PARAM_BOOLEAN,
    RD_AI_PARAM_ARRAY,
    RD_AI_PARAM_OBJECT
} rd_ai_param_type;

/* Tool parameter definition */
typedef struct rd_ai_param_def {
    const char *name;
    const char *description;
    rd_ai_param_type type;
    int required;
    const char *default_value;    /* JSON string */
    const char *enum_values;      /* Comma-separated for enum */
    int min_value;
    int max_value;
} rd_ai_param_def;

/* Tool definition */
typedef struct rd_ai_tool_def {
    rd_ai_tool_type type;
    const char *name;
    const char *description;
    const rd_ai_param_def *parameters;
    int param_count;
    const char *returns;          /* JSON schema for return value */
} rd_ai_tool_def;

/* Tool call */
typedef struct rd_ai_tool_call {
    char id[64];
    rd_ai_tool_type type;
    char *arguments;              /* JSON string */
} rd_ai_tool_call;

/* Tool result */
typedef struct rd_ai_tool_result {
    char call_id[64];
    int success;
    char *result;                 /* JSON string */
    char *error;                  /* Error message if failed */
    uint64_t execution_time_us;
} rd_ai_tool_result;

/* AI SDK context */
typedef struct rd_ai_sdk rd_ai_sdk;

/* SDK configuration */
typedef struct rd_ai_sdk_config {
    rd_connection *connection;    /* Remote connection */
    rd_input_injector *injector;  /* Input injector */
    rd_screen_capture *capture;   /* Screen capture */
    int require_confirmation;     /* Require user confirmation for actions */
    int max_concurrent_tools;     /* Max parallel tool executions */
    void (*on_tool_call)(const rd_ai_tool_call *call, void *user_data);
    void (*on_tool_result)(const rd_ai_tool_result *result, void *user_data);
    void *user_data;
} rd_ai_sdk_config;

/* Create AI SDK */
rd_ai_sdk *rd_ai_sdk_create(const rd_ai_sdk_config *config);

/* Destroy AI SDK */
void rd_ai_sdk_destroy(rd_ai_sdk *sdk);

/* Get available tools as JSON Schema */
const char *rd_ai_sdk_get_tools_schema(rd_ai_sdk *sdk);

/* Execute a tool call */
int rd_ai_sdk_execute_tool(rd_ai_sdk *sdk, const rd_ai_tool_call *call, rd_ai_tool_result *result);

/* Execute multiple tools in batch */
int rd_ai_sdk_execute_batch(rd_ai_sdk *sdk, const rd_ai_tool_call *calls, int count, rd_ai_tool_result *results);

/* Register custom tool */
int rd_ai_sdk_register_tool(rd_ai_sdk *sdk, const rd_ai_tool_def *def,
                             int (*handler)(const char *args, char **result, void *user_data),
                             void *user_data);

/* Unregister tool */
int rd_ai_sdk_unregister_tool(rd_ai_sdk *sdk, rd_ai_tool_type type);

/* Natural language to tool calls */
typedef struct rd_ai_nl_result {
    int tool_count;
    rd_ai_tool_call *calls;
    char *explanation;            /* Human-readable explanation */
} rd_ai_nl_result;

/* Parse natural language to tool calls (requires LLM integration) */
int rd_ai_sdk_parse_natural_language(rd_ai_sdk *sdk, const char *text, rd_ai_nl_result *result);

/* Free NL result */
void rd_ai_nl_result_free(rd_ai_nl_result *result);

/* Screen analysis */
typedef struct rd_ai_screen_analysis {
    char *text_content;           /* OCR'd text */
    char *ui_elements;            /* JSON array of UI elements */
    char *window_title;           /* Active window title */
    int has_changes;              /* Screen changed since last analysis */
    uint64_t timestamp_us;
} rd_ai_screen_analysis;

/* Analyze current screen */
int rd_ai_sdk_analyze_screen(rd_ai_sdk *sdk, rd_ai_screen_analysis *analysis);

/* Free screen analysis */
void rd_ai_screen_analysis_free(rd_ai_screen_analysis *analysis);

/* Wait for screen condition */
int rd_ai_sdk_wait_for_screen(rd_ai_sdk *sdk, const char *condition_json, int timeout_ms);

/* Action confirmation */
typedef enum rd_ai_confirmation {
    RD_AI_CONFIRM_ALLOW = 0,
    RD_AI_CONFIRM_DENY,
    RD_AI_CONFIRM_ALWAYS_ALLOW,
    RD_AI_CONFIRM_ALWAYS_DENY
} rd_ai_confirmation;

/* Request confirmation for action */
rd_ai_confirmation rd_ai_sdk_request_confirmation(rd_ai_sdk *sdk, const rd_ai_tool_call *call);

/* Session management */
typedef struct rd_ai_session {
    char id[64];
    uint64_t created_at;
    uint64_t last_activity;
    int tool_call_count;
    char *context;                /* Conversation context */
} rd_ai_session;

/* Create session */
rd_ai_session *rd_ai_session_create(rd_ai_sdk *sdk);

/* Destroy session */
void rd_ai_session_destroy(rd_ai_session *session);

/* Get session info */
int rd_ai_session_get_info(rd_ai_session *session, char *buffer, size_t size);

/* Default tools schema (JSON) */
extern const char *RD_AI_DEFAULT_TOOLS_SCHEMA;

#endif