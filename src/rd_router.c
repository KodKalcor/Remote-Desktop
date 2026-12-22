#include "rd_router.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Global connection list for broadcast (simplified) */
static rd_connection *g_connections[1024];
static size_t g_connection_count = 0;

static void connection_list_add(rd_connection *conn) {
    if (g_connection_count < 1024) {
        g_connections[g_connection_count++] = conn;
    }
}

static void connection_list_remove(rd_connection *conn) {
    for (size_t i = 0; i < g_connection_count; i++) {
        if (g_connections[i] == conn) {
            g_connections[i] = g_connections[g_connection_count - 1];
            g_connection_count--;
            break;
        }
    }
}

int rd_router_init(rd_router *router, const rd_router_config *config) {
    if (!router || !config) return -1;
    memset(router, 0, sizeof(*router));
    router->config = *config;

    /* Register default handlers */
    rd_router_register_handler(router, RD_MSG_HELLO, rd_handler_hello);
    rd_router_register_handler(router, RD_MSG_AUTH, rd_handler_auth);
    rd_router_register_handler(router, RD_MSG_SCREEN_FRAME, rd_handler_screen_frame);
    rd_router_register_handler(router, RD_MSG_INPUT, rd_handler_input);
    rd_router_register_handler(router, RD_MSG_AI_COMMAND, rd_handler_ai_command);
    rd_router_register_handler(router, RD_MSG_ERROR, rd_handler_error);

    return 0;
}

void rd_router_cleanup(rd_router *router) {
    if (!router) return;
    router->pending_auth = NULL;
}

int rd_router_register_handler(rd_router *router, rd_message_type type, rd_message_handler_fn handler) {
    if (!router || type >= 256) return -1;
    router->config.handlers[type] = handler;
    return 0;
}

int rd_router_process_message(rd_router *router, rd_connection *conn,
                               const rd_message_header *header, const void *payload) {
    if (!router || !conn || !header) return -1;

    rd_message_type type = (rd_message_type)header->type;

    /* Check authentication requirement */
    if (router->config.require_auth && type != RD_MSG_HELLO && type != RD_MSG_AUTH) {
        rd_auth_ctx *auth = (rd_auth_ctx *)conn->user_data;
        if (!auth || !auth->authenticated) {
            /* Send error: authentication required */
            const char *err = "Authentication required";
            rd_router_send(router, conn, RD_MSG_ERROR, err, (uint32_t)strlen(err) + 1);
            return -1;
        }
    }

    /* Get handler */
    rd_message_handler_fn handler = router->config.handlers[type];
    if (!handler) {
        /* Unknown message type */
        const char *err = "Unknown message type";
        rd_router_send(router, conn, RD_MSG_ERROR, err, (uint32_t)strlen(err) + 1);
        return -1;
    }

    /* Call handler */
    return handler(conn, header, payload, router->config.user_data);
}

int rd_router_send(rd_router *router, rd_connection *conn, rd_message_type type,
                    const void *payload, uint32_t size) {
    (void)router;
    if (!conn) return -1;
    return rd_connection_send(conn, type, payload, size);
}

int rd_router_broadcast(rd_router *router, rd_message_type type,
                         const void *payload, uint32_t size) {
    (void)router;
    int errors = 0;
    for (size_t i = 0; i < g_connection_count; i++) {
        rd_connection *conn = g_connections[i];
        if (conn && conn->state == RD_CONN_CONNECTED) {
            if (rd_connection_send(conn, type, payload, size) != 0) {
                errors++;
            }
        }
    }
    return errors == 0 ? 0 : -1;
}

/* Default handler: HELLO */
int rd_handler_hello(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data) {
    (void)header; (void)payload; (void)user_data;

    printf("[ROUTER] Received HELLO from connection\n");

    /* Send HELLO response with server info */
    const char *response = "{\"version\":1,\"server\":\"RemoteDesktop-C\",\"features\":[\"screen\",\"input\",\"ai\"]}";
    return rd_connection_send(conn, RD_MSG_HELLO, response, (uint32_t)strlen(response) + 1);
}

/* Default handler: AUTH */
int rd_handler_auth(rd_connection *conn, const rd_message_header *header,
                     const void *payload, void *user_data) {
    (void)header; (void)user_data;

    rd_router *router = (rd_router *)user_data;
    if (!router || !router->config.auth_ctx) {
        printf("[ROUTER] AUTH received but no auth context configured\n");
        return rd_connection_send(conn, RD_MSG_ERROR, "Auth not configured", 18);
    }

    rd_auth_ctx *auth = router->config.auth_ctx;
    void *response = NULL;
    uint32_t response_size = 0;

    rd_auth_result result = rd_auth_server_process(auth, payload, header->payload_size,
                                                    &response, &response_size);

    if (response) {
        rd_connection_send(conn, RD_MSG_AUTH, response, response_size);
        free(response);
    }

    switch (result) {
        case RD_AUTH_SUCCESS:
            printf("[ROUTER] Authentication successful\n");
            conn->user_data = auth;  /* Store auth context on connection */
            connection_list_add(conn);
            break;
        case RD_AUTH_PENDING:
            printf("[ROUTER] Authentication pending\n");
            break;
        case RD_AUTH_FAILED:
            printf("[ROUTER] Authentication failed\n");
            rd_connection_close(conn);
            break;
        default:
            break;
    }

    return result == RD_AUTH_SUCCESS ? 0 : -1;
}

/* Default handler: SCREEN_FRAME */
int rd_handler_screen_frame(rd_connection *conn, const rd_message_header *header,
                             const void *payload, void *user_data) {
    (void)conn; (void)header; (void)payload; (void)user_data;
    printf("[ROUTER] Received screen frame (%u bytes)\n", header->payload_size);
    /* TODO: Decode and display frame */
    return 0;
}

/* Default handler: INPUT */
int rd_handler_input(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data) {
    (void)conn; (void)header; (void)payload; (void)user_data;
    printf("[ROUTER] Received input event (%u bytes)\n", header->payload_size);
    /* TODO: Inject input */
    return 0;
}

/* Default handler: AI_COMMAND */
int rd_handler_ai_command(rd_connection *conn, const rd_message_header *header,
                           const void *payload, void *user_data) {
    (void)conn; (void)header; (void)user_data;
    printf("[ROUTER] Received AI command: %.*s\n", header->payload_size, (const char *)payload);
    /* TODO: Execute AI command */
    return 0;
}

/* Default handler: ERROR */
int rd_handler_error(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data) {
    (void)conn; (void)header; (void)user_data;
    printf("[ROUTER] Received error: %.*s\n", header->payload_size, (const char *)payload);
    return 0;
}