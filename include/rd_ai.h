#ifndef RD_AI_H
#define RD_AI_H

#include <stddef.h>

typedef enum rd_ai_action {
    RD_AI_VIEW_SCREEN,
    RD_AI_MOVE_MOUSE,
    RD_AI_CLICK,
    RD_AI_TYPE_TEXT,
    RD_AI_PRESS_KEY,
    RD_AI_OPEN_APP,
    RD_AI_UNKNOWN
} rd_ai_action;

typedef struct rd_ai_command {
    rd_ai_action action;
    int x;
    int y;
    char argument[512];
} rd_ai_command;

int rd_ai_parse(const char *json, rd_ai_command *command);
const char *rd_ai_action_name(rd_ai_action action);
int rd_ai_execute_preview(const rd_ai_command *command, char *out, size_t out_size);

#endif
