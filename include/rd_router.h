#ifndef RD_ROUTER_H
#define RD_ROUTER_H

#include <stdint.h>
#include <stddef.h>
#include "rd_protocol.h"
#include "rd_transport.h"
#include "rd_auth.h"

/* Message handler function type */
typedef int (*rd_message_handler_fn)(rd_connection *conn, const rd_message_header *header,
                                      const void *payload, void *user_data);

/* Router configuration */
typedef struct rd_router_config {
    rd_message_handler_fn handlers[256];  /* One per message type */
    void *user_data;
    rd_auth_ctx *auth_ctx;
    int require_auth;
} rd_router_config;

#define RD_ROUTER_MAX_CONNECTIONS 1024

/* Router context */
struct rd_router {
    rd_router_config config;
    rd_connection *pending_auth;  /* Connection awaiting auth */
    rd_connection *connections[RD_ROUTER_MAX_CONNECTIONS];
    size_t connection_count;
};

/* Initialize router */
int rd_router_init(rd_router *router, const rd_router_config *config);

/* Cleanup router */
void rd_router_cleanup(rd_router *router);

/* Register a message handler */
int rd_router_register_handler(rd_router *router, rd_message_type type, rd_message_handler_fn handler);

/* Process incoming message (called from transport) */
int rd_router_process_message(rd_router *router, rd_connection *conn,
                               const rd_message_header *header, const void *payload);

/* Send message through router (adds routing info) */
int rd_router_send(rd_router *router, rd_connection *conn, rd_message_type type,
                    const void *payload, uint32_t size);

/* Broadcast message to all authenticated connections */
int rd_router_broadcast(rd_router *router, rd_message_type type,
                         const void *payload, uint32_t size);

/* Track/untrack authenticated connections for broadcast delivery */
int rd_router_track_connection(rd_router *router, rd_connection *conn);
void rd_router_remove_connection(rd_router *router, rd_connection *conn);

/* Default handlers */
int rd_handler_hello(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data);
int rd_handler_auth(rd_connection *conn, const rd_message_header *header,
                     const void *payload, void *user_data);
int rd_handler_screen_frame(rd_connection *conn, const rd_message_header *header,
                             const void *payload, void *user_data);
int rd_handler_input(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data);
int rd_handler_ai_command(rd_connection *conn, const rd_message_header *header,
                           const void *payload, void *user_data);
int rd_handler_error(rd_connection *conn, const rd_message_header *header,
                      const void *payload, void *user_data);

#endif