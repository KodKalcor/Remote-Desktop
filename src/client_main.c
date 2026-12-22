#include "rd_protocol.h"
#include "rd_transport.h"
#include "rd_auth.h"
#include "rd_router.h"
#include "rd_encode.h"
#include "rd_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_PORT 21117

/* Global state */
static rd_transport *g_transport = NULL;
static rd_router *g_router = NULL;
static rd_decoder *g_decoder = NULL;
static rd_ui *g_ui = NULL;
static rd_connection *g_connection = NULL;
static int g_running = 1;
static char g_current_host[256] = {0};
static int g_current_port = DEFAULT_PORT;

/* UI callbacks */
static void on_ui_connect(const char *host, int port, const rd_connection_info *info, void *user_data) {
    (void)user_data;
    (void)info;
    
    if (g_connection) {
        rd_connection_close(g_connection);
        g_connection = NULL;
    }
    
    strncpy(g_current_host, host, sizeof(g_current_host) - 1);
    g_current_port = port;
    
    rd_ui_set_state(g_ui, RD_UI_STATE_CONNECTING, "Connecting...");
    
    /* Create transport client */
    rd_transport_config config = {0};
    rd_transport_config_default(&config);
    config.port = port;
    config.is_server = 0;
    config.use_tls = 1;
    config.verify_cert = 0;  /* Accept self-signed for now */
    
    g_transport = rd_transport_create(&config);
    if (!g_transport) {
        rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Failed to create transport");
        return;
    }
    
    /* Set up router */
    g_router = rd_router_create();
    
    /* Connect */
    if (rd_transport_connect(g_transport, host, g_router) != 0) {
        rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Connection failed");
        rd_transport_destroy(g_transport);
        g_transport = NULL;
        rd_router_destroy(g_router);
        g_router = NULL;
        return;
    }
    
    g_connection = rd_transport_get_connection(g_transport);
    if (!g_connection) {
        rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Failed to get connection");
        return;
    }
    
    /* Create decoder */
    rd_decoder_config decoder_config = {0};
    rd_decoder_config_default(&decoder_config);
    g_decoder = rd_decoder_create(&decoder_config);
    
    rd_ui_set_state(g_ui, RD_UI_STATE_AUTHENTICATING, "Authenticating...");
}

static void on_ui_disconnect(void *user_data) {
    (void)user_data;
    
    if (g_connection) {
        rd_connection_close(g_connection);
        g_connection = NULL;
    }
    
    if (g_transport) {
        rd_transport_stop(g_transport);
        rd_transport_destroy(g_transport);
        g_transport = NULL;
    }
    
    if (g_router) {
        rd_router_destroy(g_router);
        g_router = NULL;
    }
    
    if (g_decoder) {
        rd_decoder_destroy(g_decoder);
        g_decoder = NULL;
    }
    
    rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected");
}

static void on_ui_input(const rd_input_event *event, void *user_data) {
    (void)user_data;
    
    if (!g_connection) return;
    
    /* Send input to host */
    rd_message msg = {0};
    msg.type = RD_MSG_INPUT;
    msg.payload = (void *)event;
    msg.payload_size = sizeof(rd_input_event);
    rd_connection_send(g_connection, &msg);
}

static void on_ui_status_change(rd_ui_state state, const char *message, void *user_data) {
    (void)user_data;
    printf("UI Status: %d - %s\n", state, message);
}

/* Connection message handler */
static void on_client_message(rd_connection *conn, const rd_message *msg, void *user_data) {
    (void)conn; (void)user_data;
    
    switch (msg->type) {
        case RD_MSG_HELLO: {
            /* Send auth */
            rd_message auth_msg = {0};
            auth_msg.type = RD_MSG_AUTH;
            auth_msg.payload = "password123";  /* Demo password */
            auth_msg.payload_size = strlen((char *)auth_msg.payload);
            rd_connection_send(g_connection, &auth_msg);
            break;
        }
        case RD_MSG_AUTH_RESPONSE: {
            if (msg->payload_size > 0 && strstr((char *)msg->payload, "success")) {
                rd_ui_set_state(g_ui, RD_UI_STATE_CONNECTED, "Connected");
            } else {
                rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Authentication failed");
            }
            break;
        }
        case RD_MSG_SCREEN_FRAME: {
            /* Decode and display frame */
            if (g_decoder && msg->payload_size > 0) {
                rd_frame_info info = {0};
                uint8_t *output = NULL;
                size_t output_size = 0;
                
                if (rd_decoder_decode(g_decoder, msg->payload, msg->payload_size, &info, &output, &output_size) == 0) {
                    rd_ui_update_frame(g_ui, &info, output);
                    free(output);
                }
            }
            break;
        }
        case RD_MSG_AI_RESPONSE: {
            /* Handle AI response */
            printf("AI Response: %.*s\n", (int)msg->payload_size, (char *)msg->payload);
            break;
        }
        case RD_MSG_CLIPBOARD: {
            /* Handle clipboard */
            break;
        }
        case RD_MSG_FILE_TRANSFER: {
            /* Handle file transfer */
            break;
        }
        case RD_MSG_DISCONNECT: {
            rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected by host");
            break;
        }
    }
}

static void on_client_connected(rd_connection *conn, void *user_data) {
    (void)conn; (void)user_data;
    printf("Connected to host\n");
}

static void on_client_disconnected(rd_connection *conn, void *user_data) {
    (void)conn; (void)user_data;
    printf("Disconnected from host\n");
    rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected");
}

int main(int argc, char *argv[]) {
    printf("Remote Desktop Client - C11\n");
    printf("============================\n");
    
    /* Parse arguments */
    char host[256] = "127.0.0.1";
    int port = DEFAULT_PORT;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            strncpy(host, argv[++i], sizeof(host) - 1);
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [options]\n", argv[0]);
            printf("Options:\n");
            printf("  --host HOST     Set host address (default: 127.0.0.1)\n");
            printf("  --port N        Set port (default: %d)\n", DEFAULT_PORT);
            printf("  --help          Show this help\n");
            return 0;
        }
    }
    
    /* Create UI */
    rd_ui_config ui_config = {0};
    rd_ui_config_default(&ui_config);
    ui_config.width = 1280;
    ui_config.height = 720;
    strcpy(ui_config.theme, "dark");
    
    rd_ui_callbacks ui_callbacks = {0};
    ui_callbacks.on_connect = on_ui_connect;
    ui_callbacks.on_disconnect = on_ui_disconnect;
    ui_callbacks.on_input = on_ui_input;
    ui_callbacks.on_status_change = on_ui_status_change;
    
    g_ui = rd_ui_create(&ui_config, &ui_callbacks);
    if (!g_ui) {
        fprintf(stderr, "Failed to create UI\n");
        return 1;
    }
    
    /* Set up router with connection callbacks */
    g_router = rd_router_create();
    rd_router_set_callbacks(g_router, on_client_connected, on_client_disconnected, on_client_message, NULL);
    
    /* Auto-connect if host/port provided */
    if (argc > 1) {
        on_ui_connect(host, port, NULL, NULL);
    }
    
    /* Run UI message loop */
    int result = rd_ui_run(g_ui);
    
    /* Cleanup */
    rd_ui_destroy(g_ui);
    if (g_transport) rd_transport_destroy(g_transport);
    if (g_router) rd_router_destroy(g_router);
    if (g_decoder) rd_decoder_destroy(g_decoder);
    
    return result;
}