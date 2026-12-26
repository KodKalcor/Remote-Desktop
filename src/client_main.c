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
static rd_connection *g_connection = NULL;
static rd_decoder *g_decoder = NULL;
static rd_ui *g_ui = NULL;
static rd_auth_ctx *g_auth_ctx = NULL;
static rd_router g_router;
static int g_router_ready = 0;
static int g_auth_failed = 0;
static char g_current_host[256] = {0};
static uint16_t g_current_port = DEFAULT_PORT;

static void release_connection(void) {
    g_auth_failed = 0;
    if (g_transport) {
        rd_transport_destroy(g_transport);
        g_transport = NULL;
        g_connection = NULL;
    } else if (g_connection) {
        rd_connection_free(g_connection);
        g_connection = NULL;
    }
    if (g_decoder) {
        rd_decoder_destroy(g_decoder);
        g_decoder = NULL;
    }
    if (g_auth_ctx) {
        rd_auth_cleanup(g_auth_ctx);
        free(g_auth_ctx);
        g_auth_ctx = NULL;
    }
    if (g_router_ready) {
        rd_router_cleanup(&g_router);
        g_router_ready = 0;
    }
}

/* Connection message handler (registered with the router) */
static int on_client_message(rd_connection *conn, const rd_message_header *header,
                             const void *payload, void *user_data) {
    (void)user_data;
    if (!conn || !header) return -1;

    switch ((rd_message_type)header->type) {
        case RD_MSG_HELLO: {
            /* Server greeted us: start the challenge-response auth flow. */
            if (!g_auth_ctx) {
                g_auth_ctx = calloc(1, sizeof(rd_auth_ctx));
                if (!g_auth_ctx) return -1;
                rd_auth_password_config auth_config = {0};
                auth_config.password = "password123";
                rd_auth_init(g_auth_ctx, RD_AUTH_PASSWORD, &auth_config);
            }

            void *out = NULL;
            uint32_t out_size = 0;
            if (rd_auth_client_start(g_auth_ctx, &out, &out_size) == RD_AUTH_PENDING && out) {
                rd_connection_send(conn, RD_MSG_AUTH, out, out_size);
                free(out);
            }
            break;
        }
        case RD_MSG_AUTH_RESPONSE: {
            if (g_auth_ctx && payload && header->payload_size > 0) {
                void *response = NULL;
                uint32_t response_size = 0;
                rd_auth_result result = rd_auth_client_process(
                    g_auth_ctx, payload, header->payload_size, &response, &response_size);
                if (result == RD_AUTH_PENDING && response) {
                    rd_connection_send(conn, RD_MSG_AUTH, response, response_size);
                    free(response);
                } else if (result == RD_AUTH_SUCCESS) {
                    conn->authenticated = 1;
                    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_CONNECTED, "Connected");
                } else if (result != RD_AUTH_PENDING) {
                    g_auth_failed = 1;
                    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Authentication failed");
                }
                if (result != RD_AUTH_PENDING && response) free(response);
            }
            break;
        }
        case RD_MSG_SCREEN_FRAME: {
            if (g_decoder && payload && header->payload_size > 0) {
                rd_frame_info info = {0};
                uint8_t *output = NULL;
                size_t output_size = 0;
                if (rd_decoder_decode(g_decoder, (const uint8_t *)payload,
                                      header->payload_size, &info,
                                      &output, &output_size) == 0) {
                    if (g_ui) rd_ui_update_frame(g_ui, &info, output);
                    free(output);
                }
            }
            break;
        }
        case RD_MSG_AI_RESPONSE: {
            if (payload) {
                printf("AI Response: %.*s\n", (int)header->payload_size,
                       (const char *)payload);
            }
            break;
        }
        case RD_MSG_CLIPBOARD:
        case RD_MSG_FILE_TRANSFER:
            break;
        case RD_MSG_DISCONNECT: {
            if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected by host");
            break;
        }
        case RD_MSG_ERROR: {
            if (payload) {
                printf("Server error: %.*s\n", (int)header->payload_size,
                       (const char *)payload);
            }
            if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Server error");
            break;
        }
        default:
            break;
    }
    return 0;
}

static void on_client_connected(rd_connection *conn, void *user_data) {
    (void)conn; (void)user_data;
    printf("Connected to host\n");
    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_AUTHENTICATING, "Authenticating...");
}

static void on_client_disconnected(rd_connection *conn, void *user_data) {
    (void)conn; (void)user_data;
    printf("Disconnected from host\n");
    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected");
}

/* UI callbacks */
static void on_ui_connect(const char *host, uint16_t port,
                          const rd_connection_info *info, void *user_data) {
    (void)info; (void)user_data;
    if (!host || port == 0) return;

    release_connection();

    strncpy(g_current_host, host, sizeof(g_current_host) - 1);
    g_current_host[sizeof(g_current_host) - 1] = '\0';
    g_current_port = port;

    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_CONNECTING, "Connecting...");

    /* Set up router */
    rd_router_config router_config = {0};
    if (rd_router_init(&g_router, &router_config) != 0) {
        if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Failed to create router");
        return;
    }
    g_router_ready = 1;
    rd_router_register_handler(&g_router, RD_MSG_HELLO, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_AUTH_RESPONSE, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_SCREEN_FRAME, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_AI_RESPONSE, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_CLIPBOARD, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_FILE_TRANSFER, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_DISCONNECT, on_client_message);
    rd_router_register_handler(&g_router, RD_MSG_ERROR, on_client_message);

    /* Create transport client */
    rd_transport_config config = {0};
    rd_transport_config_default(&config);
    config.bind_address = g_current_host;  /* remote host for a client transport */
    config.port = g_current_port;
    config.is_server = 0;
    config.use_tls = 1;
    config.verify_peer = 0;  /* Accept self-signed for now */
    config.on_connect = on_client_connected;
    config.on_disconnect = on_client_disconnected;

    g_transport = rd_transport_create(&config);
    if (!g_transport) {
        if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Failed to create transport");
        release_connection();
        return;
    }

    if (rd_transport_start(g_transport, &g_router) != 0) {
        if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Connection failed");
        release_connection();
        return;
    }

    g_connection = rd_transport_get_connection(g_transport);
    if (!g_connection) {
        if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Failed to get connection");
        release_connection();
        return;
    }

    rd_decoder_config decoder_config = {0};
    rd_decoder_config_default(&decoder_config);
    g_decoder = rd_decoder_create(&decoder_config);

    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_AUTHENTICATING, "Authenticating...");

    /* Process the initial server HELLO if it has already arrived. */
    rd_connection_poll(g_connection, 100);
}

static void on_ui_disconnect(void *user_data) {
    (void)user_data;
    release_connection();
    if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_DISCONNECTED, "Disconnected");
}

static void on_ui_input(const rd_input_event *event, void *user_data) {
    (void)user_data;
    if (!g_connection || !event) return;
    rd_connection_send(g_connection, RD_MSG_INPUT, event, (uint32_t)sizeof(*event));
}

static void on_ui_status_change(rd_ui_state state, const char *message, void *user_data) {
    (void)user_data;
    printf("UI Status: %d - %s\n", state, message ? message : "");
}

/* Pump incoming transport messages from the UI thread timer. */
static void on_ui_tick(void *user_data) {
    (void)user_data;
    if (!g_connection) return;

    int rc = rd_connection_poll(g_connection, 0);
    if (rc < 0) {
        if (g_ui) rd_ui_set_state(g_ui, RD_UI_STATE_ERROR, "Connection lost");
        release_connection();
        return;
    }
    if (g_auth_failed) {
        release_connection();
    }
}

int main(int argc, char *argv[]) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    printf("Remote Desktop Client - C11\n");
    printf("============================\n");

    char host[256] = "127.0.0.1";
    int port = DEFAULT_PORT;
    int auto_connect = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            strncpy(host, argv[++i], sizeof(host) - 1);
            host[sizeof(host) - 1] = '\0';
            auto_connect = 1;
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
            auto_connect = 1;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [options]\n", argv[0]);
            printf("Options:\n");
            printf("  --host HOST     Set host address (default: 127.0.0.1)\n");
            printf("  --port N        Set port (default: %d)\n", DEFAULT_PORT);
            printf("  --help          Show this help\n");
            return 0;
        }
    }

    rd_ui_config ui_config = {0};
    rd_ui_config_default(&ui_config);
    ui_config.width = 1280;
    ui_config.height = 720;
    strncpy(ui_config.theme, "dark", sizeof(ui_config.theme) - 1);

    rd_ui_callbacks ui_callbacks = {0};
    ui_callbacks.on_connect = on_ui_connect;
    ui_callbacks.on_disconnect = on_ui_disconnect;
    ui_callbacks.on_input = on_ui_input;
    ui_callbacks.on_status_change = on_ui_status_change;
    ui_callbacks.on_tick = on_ui_tick;

    g_ui = rd_ui_create(&ui_config, &ui_callbacks);
    if (!g_ui) {
        fprintf(stderr, "Failed to create UI\n");
        return 1;
    }

    if (auto_connect) {
        on_ui_connect(host, (uint16_t)port, NULL, NULL);
    }

    int result = rd_ui_run(g_ui);

    release_connection();
    rd_ui_destroy(g_ui);
    g_ui = NULL;
    return result;
}
