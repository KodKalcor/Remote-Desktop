#ifndef RD_AUTH_H
#define RD_AUTH_H

#include <stdint.h>
#include <stddef.h>
#include "rd_protocol.h"
#include "rd_transport.h"

/* Authentication methods */
typedef enum rd_auth_method {
    RD_AUTH_NONE = 0,
    RD_AUTH_PASSWORD,
    RD_AUTH_KEY_PAIR,
    RD_AUTH_TOKEN
} rd_auth_method;

/* Authentication result */
typedef enum rd_auth_result {
    RD_AUTH_SUCCESS = 0,
    RD_AUTH_FAILED,
    RD_AUTH_PENDING,
    RD_AUTH_UNSUPPORTED
} rd_auth_result;

/* Authentication context */
typedef struct rd_auth_ctx {
    rd_auth_method method;
    void *method_data;          /* For password auth: password hash */
    size_t method_data_len;
    unsigned char challenge[32]; /* Server-side challenge */
    int has_challenge;
    int password_is_plaintext;   /* Client side: method_data holds password */
    int authenticated;
    char *peer_id;
    char *session_token;
    uint64_t session_id;
} rd_auth_ctx;

/* Password authentication config */
typedef struct rd_auth_password_config {
    const char *password_hash;  /* Server side: $pbkdf2-sha256$iter$salt$hash */
    const char *salt;
    const char *password;       /* Client side: plaintext password for challenge-response */
} rd_auth_password_config;

/* Key pair authentication config */
typedef struct rd_auth_keypair_config {
    const char *public_key_pem;
    const char *private_key_pem;
} rd_auth_keypair_config;

/* Initialize auth context */
int rd_auth_init(rd_auth_ctx *ctx, rd_auth_method method, const void *config);

/* Cleanup auth context */
void rd_auth_cleanup(rd_auth_ctx *ctx);

/* Server-side: process auth message from client */
rd_auth_result rd_auth_server_process(rd_auth_ctx *ctx, const void *payload, uint32_t size,
                                       void **response, uint32_t *response_size);

/* Client-side: initiate authentication */
rd_auth_result rd_auth_client_start(rd_auth_ctx *ctx, void **payload, uint32_t *size);

/* Client-side: process auth response from server */
rd_auth_result rd_auth_client_process(rd_auth_ctx *ctx, const void *payload, uint32_t size,
                                       void **response, uint32_t *response_size);

/* Generate password hash (Argon2id) */
int rd_auth_hash_password(const char *password, char **hash_out, char **salt_out);

/* Verify password against hash */
int rd_auth_verify_password(const char *password, const char *hash, const char *salt);

/* Generate key pair for key-based auth */
int rd_auth_generate_keypair(char **public_key_pem, char **private_key_pem);

/* Compute session token */
int rd_auth_compute_session_token(const rd_auth_ctx *ctx, char *token_out, size_t token_size);

/* Message types for auth protocol */
#define RD_AUTH_MSG_HELLO        0x10
#define RD_AUTH_MSG_CHALLENGE    0x11
#define RD_AUTH_MSG_RESPONSE     0x12
#define RD_AUTH_MSG_SUCCESS      0x13
#define RD_AUTH_MSG_FAILURE      0x14
#define RD_AUTH_MSG_KEY_EXCHANGE 0x15

#endif