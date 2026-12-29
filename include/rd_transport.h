#ifndef RD_TRANSPORT_H
#define RD_TRANSPORT_H

#include <stdint.h>
#include <stddef.h>
#include "rd_protocol.h"

#ifdef _WIN32
#include <winsock2.h>
#define RD_SOCKET_EVENT (WM_APP+137)
typedef SOCKET rd_socket_t;
#define RD_SOCKET_INVALID INVALID_SOCKET
#define RD_SOCKET_ERROR SOCKET_ERROR
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int rd_socket_t;
#define RD_SOCKET_INVALID -1
#define RD_SOCKET_ERROR -1
#endif

/* TLS context */
typedef struct rd_tls_ctx rd_tls_ctx;
typedef struct rd_connection rd_connection;
typedef struct rd_router rd_router;

/* Connection state */
typedef enum rd_connection_state {
    RD_CONN_DISCONNECTED = 0,
    RD_CONN_CONNECTING,
    RD_CONN_HANDSHAKE,
    RD_CONN_AUTHENTICATING,
    RD_CONN_CONNECTED,
    RD_CONN_ERROR
} rd_connection_state;

/* Callbacks */
typedef void (*rd_on_connect_fn)(rd_connection *conn, void *user_data);
typedef void (*rd_on_disconnect_fn)(rd_connection *conn, void *user_data);
typedef int (*rd_on_message_fn)(rd_connection *conn, const rd_message_header *header, const void *payload, void *user_data);
typedef void (*rd_on_error_fn)(rd_connection *conn, int error_code, void *user_data);

/* Connection object */
struct rd_connection {
    rd_socket_t socket;
    uint64_t accepted_ms;
    rd_tls_ctx *tls;
    rd_connection_state state;
    uint8_t *recv_buffer;
    size_t recv_buffer_size;
    size_t recv_buffer_capacity;
    struct rd_packet *head, *tail;
    size_t queued;
    uint32_t next_message_id;
    void *user_data;

    /* Internal transport delivery state */
    rd_on_message_fn on_message;
    void *callback_user_data;
    char peer_addr[64];

    /* Router/auth state */
    int authenticated;
    void *auth_ctx;
    struct rd_router *router;
};

/* Server object */
typedef struct rd_server rd_server;

/* Transport configuration */
typedef struct rd_transport_config {
    const char *bind_address;
    uint16_t port;
    const char *cert_file;
    const char *key_file;
    const char *ca_file;
    int verify_peer;
    int use_tls;
    int is_server;
    const unsigned char *pairing_key; /* 16 bytes, kept by caller until stopped */
    const unsigned char *personal_key;
    int allow_requests,login_method,device_protocol;
    int retry_lookup; /* switching login only, before a TLS connection exists */
    int single_peer;
    const char *relay_room; /* 8 hex characters, separate from the key */
    const char *alternate_relay;
    uint16_t alternate_port;
    int register_id;
    rd_on_connect_fn on_connect;
    rd_on_disconnect_fn on_disconnect;
    rd_on_message_fn on_message;
    rd_on_error_fn on_error;
    void (*on_tick)(void *user_data);  /* Called from the transport loop (server thread) */
    void *user_data;
} rd_transport_config;

/* Default transport configuration */
int rd_login_method(const rd_connection *c);
int rd_login_code(rd_connection *c,char code[10]);
int rd_login_supported(const rd_connection *c);
int rd_can_switch(const rd_connection *c);
int rd_switch_ack_peer(const rd_connection *c);
int rd_phone_peer(const rd_connection *c);
int rd_fast_peer(const rd_connection *c);
int rd_windows_peer(const rd_connection *c);
int rd_agent_peer(const rd_connection *c);
int rd_device_peer(const rd_connection *c);
int rd_device_channel(rd_connection *c,unsigned char out[32]);
int rd_resume_peer(const rd_connection *c);
void rd_transport_config_default(rd_transport_config *config);

/* Transport object (opaque)*/
typedef struct rd_transport rd_transport;

/* Create transport (client or server) */
int rd_transport_init(void);
rd_transport *rd_transport_create(const rd_transport_config *config);

/* Destroy transport */
void rd_transport_destroy(rd_transport *transport);

/* Start transport (server listens, client connects) */
int rd_transport_start(rd_transport *transport, rd_router *router);
int rd_transport_poll_server(rd_transport *transport);
uint16_t rd_transport_listening_port(rd_transport *transport);

/* Stop transport */
void rd_transport_stop(rd_transport *transport);

/* Get connection from transport (for client) */
rd_connection *rd_transport_get_connection(rd_transport *transport);

/* Get peer address */
const char *rd_transport_get_peer_addr(rd_connection *conn);

/* Send message over connection */
int rd_connection_send(rd_connection *conn, rd_message_type type, const void *payload, uint32_t size);

/* Receive and process messages (non-blocking, call in loop) */
int rd_connection_poll(rd_connection *conn, int timeout_ms);
int rd_connection_displays(const rd_connection *conn);

/* Close connection gracefully */
void rd_connection_close(rd_connection *conn);

/* Free connection resources */
void rd_connection_free(rd_connection *conn);

/* Set user data on connection */
void rd_connection_set_user_data(rd_connection *conn, void *data);

/* Get user data from connection */
void *rd_connection_get_user_data(const rd_connection *conn);

/* Get connection state */
rd_connection_state rd_connection_get_state(const rd_connection *conn);

/* Generate self-signed certificate for testing */
int rd_generate_self_signed_cert(const char *cert_path, const char *key_path, const char *common_name);

#endif
