#ifndef RD_NL_PARSER_H
#define RD_NL_PARSER_H

#include "rd_ai_tools.h"
#include <stddef.h>

/* Natural language to tool calls parser context */
typedef struct rd_nl_parser rd_nl_parser;

/* Parser configuration */
typedef struct rd_nl_parser_config {
    rd_ai_sdk *sdk;                           /* AI SDK for tool validation */
    const char *llm_endpoint;                 /* HTTP endpoint for LLM API */
    const char *api_key;                      /* Authentication key */
    const char *model;                        /* Model name (e.g., "gpt-4") */
    int timeout_ms;                           /* Request timeout */
    void (*on_debug_log)(const char *msg, void *user_data);  /* Debug callback */
    void *user_data;
} rd_nl_parser_config;

/* Create parser */
rd_nl_parser *rd_nl_parser_create(const rd_nl_parser_config *config);

/* Destroy parser */
void rd_nl_parser_destroy(rd_nl_parser *parser);

/* Parse natural language to tool calls */
typedef struct rd_parsed_action {
    char *explanation;                        /* Human-readable explanation */
    int tool_call_count;
    rd_ai_tool_call *tool_calls;              /* Array of tool calls */
    char *confirmation_prompt;                /* User confirmation prompt if needed */
    int requires_confirmation;                /* Whether confirmation is needed */
} rd_parsed_action;

/* Parse request */
typedef struct rd_parse_request {
    const char *user_input;                   /* What the user said */
    const char *context;                      /* Prior conversation context (JSON array) */
    const char *screen_description;           /* Current screen state description */
    const char *available_apps;               /* List of apps available on system */
    int safety_level;                         /* 0-100 (higher = more restrictive) */
    int allow_side_effects;                   /* Whether destructive actions allowed */
} rd_parse_request;

/* Parse natural language */
int rd_nl_parser_parse(rd_nl_parser *parser, const rd_parse_request *request, rd_parsed_action *result);

/* Free parsed action */
void rd_parsed_action_free(rd_parsed_action *action);

/* Cache for previous actions/decisions */
typedef struct rd_decision_cache_entry {
    char *input_signature;                    /* Hash of input context */
    char *approved_actions;                   /* Previously approved actions */
    uint64_t timestamp;                       /* When cached */
    int approval_count;                       /* How many times approved */
} rd_decision_cache_entry;

/* Decision cache */
typedef struct rd_decision_cache {
    rd_decision_cache_entry *entries;
    int entry_count;
    int entry_capacity;
    int max_entries;                          /* Maximum entries to keep */
    int min_approval_count;                   /* Minimum approvals before caching */
} rd_decision_cache;

/* Create decision cache */
rd_decision_cache *rd_decision_cache_create(int max_entries);

/* Destroy decision cache */
void rd_decision_cache_destroy(rd_decision_cache *cache);

/* Check if action should be automatically approved */
int rd_decision_cache_should_approve(rd_decision_cache *cache, const rd_parse_request *request, 
                                     const rd_parsed_action *action);

/* Cache approved action */
void rd_decision_cache_store_approval(rd_decision_cache *cache, const rd_parse_request *request, 
                                      const rd_parsed_action *action);

/* Clear cache */
void rd_decision_cache_clear(rd_decision_cache *cache);

/* Safety evaluator */
typedef enum rd_action_risk {
    RD_RISK_NONE = 0,                         /* No risk */
    RD_RISK_LOW,                              /* Minor system changes */
    RD_RISK_MEDIUM,                           /* File modifications */
    RD_RISK_HIGH,                             /* System configuration */
    RD_RISK_CRITICAL                          /* Destructive actions */
} rd_action_risk;

/* Evaluate risk level of parsed action */
rd_action_risk rd_action_evaluator_assess_risk(const rd_parsed_action *action, const rd_ai_sdk *sdk);

/* Redact sensitive information (paths, content) */
void rd_action_redactor_redact_sensitive(rd_parsed_action *action);

/* Validation rules */
typedef struct rd_validation_rule {
    rd_ai_tool_type tool_type;
    const char *parameter_pattern;            /* Regex pattern for parameter validation */
    int (*validator)(const char *param_value, void *user_data);
    void *user_data;
    const char *error_message;
} rd_validation_rule;

/* Validator */
typedef struct rd_action_validator {
    rd_validation_rule *rules;
    int rule_count;
    int strict_mode;                          /* Reject on any validation failure */
} rd_action_validator;

/* Validate parsed action */
int rd_action_validator_check(const rd_action_validator *validator, const rd_parsed_action *action);

/* Create default validator (security-conscious) */
rd_action_validator *rd_action_validator_create_default(void);

/* Destroy validator */
void rd_action_validator_destroy(rd_action_validator *validator);

/* Prompt formatter - creates prompts for different LLMs */
typedef struct rd_prompt_template {
    const char *system_prompt;
    const char *user_prompt_format;
    const char *response_format_instructions;
} rd_prompt_template;

/* Format prompt for LLM */
char *rd_prompt_formatter_create_prompt(const rd_prompt_template *template, const rd_parse_request *request);

/* Built-in prompt templates */
extern const rd_prompt_template RD_PROMPT_TEMPLATE_GPT;
extern const rd_prompt_template RD_PROMPT_TEMPLATE_CLAUDE;
extern const rd_prompt_template RD_PROMPT_TEMPLATE_LLAMA;

#endif