#include "rd_auth.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

/* mbedTLS for crypto */
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/sha256.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/error.h>
#include <mbedtls/base64.h>

/* For Argon2id - using mbedTLS PBKDF2 as fallback */
#include <mbedtls/pkcs5.h>

typedef struct rd_pbkdf2_parts {
    unsigned int iterations;
    unsigned char salt[32];
    size_t salt_len;
    unsigned char hash[64];
    size_t hash_len;
} rd_pbkdf2_parts;

/* Parse "$pbkdf2-sha256$<iterations>$<salt_b64>$<hash_b64>" */
static int parse_pbkdf2_hash(const char *hash, rd_pbkdf2_parts *parts) {
    if (!hash || !parts) return -1;
    memset(parts, 0, sizeof(*parts));
    if (strncmp(hash, "$pbkdf2-sha256$", 15) != 0) return -1;

    const char *p = hash + 15;
    char *endptr = NULL;
    long iterations = strtol(p, &endptr, 10);
    if (endptr == p || *endptr != '$' || iterations <= 0 || iterations > 10000000) return -1;
    p = endptr + 1;

    const char *salt_b64 = p;
    p = strchr(p, '$');
    if (!p || p == salt_b64) return -1;
    size_t salt_b64_len = (size_t)(p - salt_b64);
    p++;

    const char *hash_b64 = p;
    size_t hash_b64_len = strlen(hash_b64);
    if (hash_b64_len == 0) return -1;

    if (mbedtls_base64_decode(parts->salt, sizeof(parts->salt), &parts->salt_len,
                              (const unsigned char *)salt_b64, salt_b64_len) != 0) {
        return -1;
    }
    if (mbedtls_base64_decode(parts->hash, sizeof(parts->hash), &parts->hash_len,
                              (const unsigned char *)hash_b64, hash_b64_len) != 0) {
        return -1;
    }
    if (parts->salt_len == 0 || parts->hash_len == 0) return -1;
    parts->iterations = (unsigned int)iterations;
    return 0;
}

static int compute_hmac_sha256(const unsigned char *key, size_t key_len,
                              const unsigned char *data, size_t data_len,
                              unsigned char out[32]) {
    mbedtls_md_context_t md_ctx;
    mbedtls_md_init(&md_ctx);
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md_setup(&md_ctx, info, 1) != 0) {
        mbedtls_md_free(&md_ctx);
        return -1;
    }
    int ret = mbedtls_md_hmac_starts(&md_ctx, key, key_len);
    if (ret == 0) ret = mbedtls_md_hmac_update(&md_ctx, data, data_len);
    if (ret == 0) ret = mbedtls_md_hmac_finish(&md_ctx, out);
    mbedtls_md_free(&md_ctx);
    return ret == 0 ? 0 : -1;
}

static uint32_t read_be32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void write_be32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* Constant-time comparison */
static int constant_time_equal(const unsigned char *a, const unsigned char *b, size_t len) {
    unsigned char diff = 0;
    for (size_t i = 0; i < len; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

/* Simple random bytes for nonce/challenge */
static int generate_random_bytes(void *buf, size_t len) {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    const char *pers = "rd_auth";
    int ret;

    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr_drbg);

    ret = mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                (const unsigned char *)pers, strlen(pers));
    if (ret != 0) goto cleanup;

    ret = mbedtls_ctr_drbg_random(&ctr_drbg, (unsigned char *)buf, len);

cleanup:
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);
    return ret;
}

/* Internal: serialize auth message */
static int auth_msg_serialize(uint8_t msg_type, const void *data, uint32_t data_len,
                               void **out, uint32_t *out_len) {
    *out_len = 1 + data_len;
    *out = malloc(*out_len);
    if (!*out) return -1;
    ((uint8_t *)*out)[0] = msg_type;
    if (data_len > 0) {
        memcpy((uint8_t *)*out + 1, data, data_len);
    }
    return 0;
}

/* Internal: parse auth message */
static int auth_msg_parse(const void *data, uint32_t size, uint8_t *msg_type,
                           const void **payload, uint32_t *payload_len) {
    if (size < 1) return -1;
    *msg_type = ((const uint8_t *)data)[0];
    *payload = (const uint8_t *)data + 1;
    *payload_len = size - 1;
    return 0;
}

int rd_auth_init(rd_auth_ctx *ctx, rd_auth_method method, const void *config) {
    if (!ctx) return -1;
    memset(ctx, 0, sizeof(*ctx));
    ctx->method = method;
    ctx->authenticated = 0;
    ctx->session_id = 0;
    ctx->has_challenge = 0;

    /* Generate session ID */
    generate_random_bytes(&ctx->session_id, sizeof(ctx->session_id));

    switch (method) {
        case RD_AUTH_PASSWORD: {
            const rd_auth_password_config *pc = (const rd_auth_password_config *)config;
            if (pc && pc->password_hash && pc->password_hash[0]) {
                /* Server: store the PBKDF2 hash string */
                ctx->method_data = strdup(pc->password_hash);
                ctx->method_data_len = strlen(pc->password_hash);
                ctx->password_is_plaintext = 0;
            } else if (pc && pc->password) {
                /* Client: keep password for deriving the challenge-response key */
                ctx->method_data = strdup(pc->password);
                ctx->method_data_len = strlen(pc->password);
                ctx->password_is_plaintext = 1;
            }
            break;
        }
        case RD_AUTH_KEY_PAIR: {
            const rd_auth_keypair_config *kc = (const rd_auth_keypair_config *)config;
            if (kc) {
                size_t pub_len = kc->public_key_pem ? strlen(kc->public_key_pem) : 0;
                size_t priv_len = kc->private_key_pem ? strlen(kc->private_key_pem) : 0;
                ctx->method_data_len = pub_len + priv_len + 2;
                ctx->method_data = malloc(ctx->method_data_len);
                if (ctx->method_data) {
                    char *p = ctx->method_data;
                    if (pub_len) { memcpy(p, kc->public_key_pem, pub_len); p[pub_len] = '\0'; p += pub_len + 1; }
                    else { *p++ = '\0'; }
                    if (priv_len) { memcpy(p, kc->private_key_pem, priv_len); p[priv_len] = '\0'; }
                    else { *p = '\0'; }
                }
            }
            break;
        }
        case RD_AUTH_TOKEN:
        case RD_AUTH_NONE:
        default:
            break;
    }

    return 0;
}

void rd_auth_cleanup(rd_auth_ctx *ctx) {
    if (!ctx) return;
    free(ctx->method_data);
    free(ctx->peer_id);
    free(ctx->session_token);
    memset(ctx, 0, sizeof(*ctx));
}

/* Password hashing using PBKDF2-HMAC-SHA256 (as Argon2id fallback) */
int rd_auth_hash_password(const char *password, char **hash_out, char **salt_out) {
    unsigned char salt[16];
    unsigned char hash[32];
    char *encoded;
    int ret;

    if ((ret = generate_random_bytes(salt, sizeof(salt))) != 0) return ret;

    ret = mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
                                     (const unsigned char *)password, strlen(password),
                                     salt, sizeof(salt),
                                     100000,  /* iterations */
                                     sizeof(hash), hash);
    if (ret != 0) return ret;

    /* Format: $pbkdf2-sha256$iterations$salt$hash */
    encoded = malloc(256);
    if (!encoded) return -1;

    /* Base64 encode salt and hash */
    char salt_b64[32], hash_b64[56];
    size_t olen;
    mbedtls_base64_encode((unsigned char *)salt_b64, sizeof(salt_b64), &olen, salt, sizeof(salt));
    salt_b64[olen] = '\0';
    mbedtls_base64_encode((unsigned char *)hash_b64, sizeof(hash_b64), &olen, hash, sizeof(hash));
    hash_b64[olen] = '\0';

    snprintf(encoded, 256, "$pbkdf2-sha256$100000$%s$%s", salt_b64, hash_b64);

    *hash_out = encoded;
    *salt_out = strdup(salt_b64);
    return 0;
}

int rd_auth_verify_password(const char *password, const char *hash, const char *salt) {
    (void)salt;
    if (!password || !hash) return -1;

    rd_pbkdf2_parts parts;
    if (parse_pbkdf2_hash(hash, &parts) != 0 || parts.hash_len != 32) return -1;

    unsigned char computed_hash[32];
    int ret = mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
                                         (const unsigned char *)password, strlen(password),
                                         parts.salt, parts.salt_len,
                                         parts.iterations, sizeof(computed_hash), computed_hash);
    if (ret != 0) return -1;

    return constant_time_equal(computed_hash, parts.hash, parts.hash_len) ? 0 : -1;
}

/* Key pair generation */
int rd_auth_generate_keypair(char **public_key_pem, char **private_key_pem) {
    mbedtls_pk_context key;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    const char *pers = "rd_keypair";
    unsigned char pub_buf[1024], priv_buf[2048];
    size_t pub_len, priv_len;
    int ret = -1;

    mbedtls_pk_init(&key);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr_drbg);

    if ((ret = mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                     (const unsigned char *)pers, strlen(pers))) != 0) goto cleanup;

    if ((ret = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY))) != 0) goto cleanup;
    if ((ret = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key),
                                   mbedtls_ctr_drbg_random, &ctr_drbg)) != 0) goto cleanup;

    if ((ret = mbedtls_pk_write_pubkey_pem(&key, pub_buf, sizeof(pub_buf))) != 0) goto cleanup;
    pub_len = strlen((char *)pub_buf);

    if ((ret = mbedtls_pk_write_key_pem(&key, priv_buf, sizeof(priv_buf))) != 0) goto cleanup;
    priv_len = strlen((char *)priv_buf);

    *public_key_pem = malloc(pub_len + 1);
    *private_key_pem = malloc(priv_len + 1);
    if (!*public_key_pem || !*private_key_pem) { ret = -1; goto cleanup; }

    memcpy(*public_key_pem, pub_buf, pub_len + 1);
    memcpy(*private_key_pem, priv_buf, priv_len + 1);
    ret = 0;

cleanup:
    mbedtls_pk_free(&key);
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);
    return ret;
}

/* Session token computation using HKDF */
int rd_auth_compute_session_token(const rd_auth_ctx *ctx, char *token_out, size_t token_size) {
    if (!ctx || !token_out || token_size < 65) return -1;

    unsigned char okm[32];
    const char *info = "RemoteDesktop-SessionToken";

    /* Use session ID and method data as input key material */
    unsigned char ikm[64];
    memcpy(ikm, &ctx->session_id, 8);
    if (ctx->method_data && ctx->method_data_len > 0) {
        size_t copy_len = ctx->method_data_len > 56 ? 56 : ctx->method_data_len;
        memcpy(ikm + 8, ctx->method_data, copy_len);
    }

    int ret = mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                           NULL, 0,  /* no salt */
                           ikm, sizeof(ikm),
                           (const unsigned char *)info, strlen(info),
                           okm, sizeof(okm));
    if (ret != 0) return ret;

    /* Hex encode */
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        token_out[i * 2] = hex[okm[i] >> 4];
        token_out[i * 2 + 1] = hex[okm[i] & 0xF];
    }
    token_out[64] = '\0';
    return 0;
}

/* Server-side auth processing */
rd_auth_result rd_auth_server_process(rd_auth_ctx *ctx, const void *payload, uint32_t size,
                                       void **response, uint32_t *response_size) {
    if (!ctx || !response || !response_size) return RD_AUTH_FAILED;

    uint8_t msg_type;
    const void *msg_payload;
    uint32_t msg_payload_len;

    if (auth_msg_parse(payload, size, &msg_type, &msg_payload, &msg_payload_len) != 0) {
        return RD_AUTH_FAILED;
    }

    switch (msg_type) {
        case RD_AUTH_MSG_HELLO: {
            /* Client hello - send challenge */
            unsigned char challenge[32];
            if (generate_random_bytes(challenge, sizeof(challenge)) != 0) {
                return RD_AUTH_FAILED;
            }

            /* Store challenge for verification */
            memcpy(ctx->challenge, challenge, sizeof(challenge));
            ctx->has_challenge = 1;

            if (ctx->method == RD_AUTH_PASSWORD) {
                rd_pbkdf2_parts parts;
                if (parse_pbkdf2_hash((const char *)ctx->method_data, &parts) != 0 ||
                    parts.salt_len > 255) {
                    return RD_AUTH_FAILED;
                }
                /* CHALLENGE payload: iterations(4 BE) + salt_len(1) + salt + challenge(32) */
                unsigned char body[5 + 32 + 255];
                write_be32(body, parts.iterations);
                body[4] = (unsigned char)parts.salt_len;
                memcpy(body + 5, parts.salt, parts.salt_len);
                memcpy(body + 5 + parts.salt_len, challenge, sizeof(challenge));
                uint32_t body_len = 5 + (uint32_t)parts.salt_len + 32;
                return auth_msg_serialize(RD_AUTH_MSG_CHALLENGE, body, body_len,
                                          response, response_size) == 0
                       ? RD_AUTH_PENDING : RD_AUTH_FAILED;
            }

            return auth_msg_serialize(RD_AUTH_MSG_CHALLENGE, challenge, sizeof(challenge),
                                      response, response_size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
        }

        case RD_AUTH_MSG_RESPONSE: {
            /* Client response to challenge */
            if (ctx->method == RD_AUTH_PASSWORD) {
                /* Client sends HMAC-SHA256(PBKDF2(password, salt), challenge) */
                if (!ctx->method_data) return RD_AUTH_FAILED;
                rd_pbkdf2_parts parts;
                if (parse_pbkdf2_hash((const char *)ctx->method_data, &parts) != 0) {
                    return RD_AUTH_FAILED;
                }

                unsigned char expected[32];
                if (compute_hmac_sha256(parts.hash, parts.hash_len,
                                       ctx->challenge, sizeof(ctx->challenge), expected) != 0) {
                    return RD_AUTH_FAILED;
                }

                if (msg_payload_len == 32 &&
                    constant_time_equal(expected, (const unsigned char *)msg_payload, 32)) {
                    ctx->authenticated = 1;
                    free(ctx->session_token);
                    ctx->session_token = malloc(65);
                    if (!ctx->session_token ||
                        rd_auth_compute_session_token(ctx, ctx->session_token, 65) != 0) {
                        free(ctx->session_token);
                        ctx->session_token = NULL;
                        return RD_AUTH_FAILED;
                    }
                    return auth_msg_serialize(RD_AUTH_MSG_SUCCESS, ctx->session_token, 64,
                                              response, response_size) == 0 ? RD_AUTH_SUCCESS : RD_AUTH_FAILED;
                }
            } else if (ctx->method == RD_AUTH_KEY_PAIR) {
                /* Verify ECDSA signature of challenge */
                /* Client signs challenge with private key, we verify with public key */
                mbedtls_pk_context pk;
                mbedtls_pk_init(&pk);
                const char *pub_key = ctx->method_data;
                if (mbedtls_pk_parse_public_key(&pk, (const unsigned char *)pub_key, strlen(pub_key) + 1) == 0) {
                    if (mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, ctx->method_data, ctx->method_data_len,
                                          msg_payload, msg_payload_len) == 0) {
                        ctx->authenticated = 1;
                        mbedtls_pk_free(&pk);
                        rd_auth_compute_session_token(ctx, ctx->session_token = malloc(65), 65);
                        return auth_msg_serialize(RD_AUTH_MSG_SUCCESS, ctx->session_token, 64,
                                                  response, response_size) == 0 ? RD_AUTH_SUCCESS : RD_AUTH_FAILED;
                    }
                }
                mbedtls_pk_free(&pk);
            }
            return auth_msg_serialize(RD_AUTH_MSG_FAILURE, NULL, 0, response, response_size) == 0
                   ? RD_AUTH_FAILED : RD_AUTH_FAILED;
        }

        case RD_AUTH_MSG_KEY_EXCHANGE: {
            /* ECDH key exchange for forward secrecy */
            /* Not fully implemented yet */
            return RD_AUTH_UNSUPPORTED;
        }

        default:
            return RD_AUTH_FAILED;
    }
}

/* Client-side auth initiation */
rd_auth_result rd_auth_client_start(rd_auth_ctx *ctx, void **payload, uint32_t *size) {
    if (!ctx || !payload || !size) return RD_AUTH_FAILED;

    /* Send HELLO with supported auth methods */
    uint8_t methods[] = {RD_AUTH_PASSWORD, RD_AUTH_KEY_PAIR, RD_AUTH_NONE};
    return auth_msg_serialize(RD_AUTH_MSG_HELLO, methods, sizeof(methods),
                              payload, size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
}

/* Client-side auth response processing */
rd_auth_result rd_auth_client_process(rd_auth_ctx *ctx, const void *payload, uint32_t size,
                                       void **response, uint32_t *response_size) {
    if (!ctx || !response || !response_size) return RD_AUTH_FAILED;

    uint8_t msg_type;
    const void *msg_payload;
    uint32_t msg_payload_len;

    if (auth_msg_parse(payload, size, &msg_type, &msg_payload, &msg_payload_len) != 0) {
        return RD_AUTH_FAILED;
    }

    switch (msg_type) {
        case RD_AUTH_MSG_CHALLENGE: {
            if (ctx->method == RD_AUTH_PASSWORD) {
                /* Payload: iterations(4 BE) + salt_len(1) + salt + challenge(32) */
                if (msg_payload_len < 5) return RD_AUTH_FAILED;
                const unsigned char *body = (const unsigned char *)msg_payload;
                uint32_t iterations = read_be32(body);
                size_t salt_len = body[4];
                if (iterations == 0 || salt_len == 0 || salt_len > 64 ||
                    msg_payload_len != 5 + salt_len + 32) {
                    return RD_AUTH_FAILED;
                }
                const unsigned char *salt = body + 5;
                const unsigned char *challenge = body + 5 + salt_len;
                memcpy(ctx->challenge, challenge, 32);
                ctx->has_challenge = 1;

                unsigned char key[64];
                size_t key_len = 0;
                if (ctx->password_is_plaintext) {
                    if (!ctx->method_data) return RD_AUTH_FAILED;
                    if (mbedtls_pkcs5_pbkdf2_hmac_ext(
                            MBEDTLS_MD_SHA256,
                            (const unsigned char *)ctx->method_data,
                            strlen((const char *)ctx->method_data),
                            salt, salt_len, iterations, 32, key) != 0) {
                        return RD_AUTH_FAILED;
                    }
                    key_len = 32;
                } else {
                    rd_pbkdf2_parts parts;
                    if (!ctx->method_data ||
                        parse_pbkdf2_hash((const char *)ctx->method_data, &parts) != 0 ||
                        parts.hash_len > sizeof(key)) {
                        return RD_AUTH_FAILED;
                    }
                    memcpy(key, parts.hash, parts.hash_len);
                    key_len = parts.hash_len;
                }

                unsigned char hmac[32];
                if (compute_hmac_sha256(key, key_len, challenge, 32, hmac) != 0) {
                    return RD_AUTH_FAILED;
                }
                return auth_msg_serialize(RD_AUTH_MSG_RESPONSE, hmac, sizeof(hmac),
                                          response, response_size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
            }

            /* Store challenge */
            if (msg_payload_len > sizeof(ctx->challenge)) return RD_AUTH_FAILED;
            memcpy(ctx->challenge, msg_payload, msg_payload_len);
            ctx->has_challenge = 1;

            if (ctx->method == RD_AUTH_KEY_PAIR) {
                /* Sign challenge with private key */
                mbedtls_pk_context pk;
                mbedtls_pk_init(&pk);
                const char *priv_key = (const char *)ctx->method_data + strlen(ctx->method_data) + 1;
                if (mbedtls_pk_parse_key(&pk, (const unsigned char *)priv_key, strlen(priv_key) + 1,
                                         NULL, 0, mbedtls_ctr_drbg_random, NULL) == 0) {
                    unsigned char sig[128];
                    size_t sig_len;
                    mbedtls_entropy_context entropy;
                    mbedtls_ctr_drbg_context ctr_drbg;
                    mbedtls_entropy_init(&entropy);
                    mbedtls_ctr_drbg_init(&ctr_drbg);
                    mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                          (const unsigned char *)"rd_sign", 7);

                    int ret = mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, msg_payload, msg_payload_len,
                                              sig, sizeof(sig), &sig_len,
                                              mbedtls_ctr_drbg_random, &ctr_drbg);

                    mbedtls_ctr_drbg_free(&ctr_drbg);
                    mbedtls_entropy_free(&entropy);
                    mbedtls_pk_free(&pk);

                    if (ret == 0) {
                        return auth_msg_serialize(RD_AUTH_MSG_RESPONSE, sig, sig_len,
                                                  response, response_size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
                    }
                }
                mbedtls_pk_free(&pk);
            }
            return RD_AUTH_FAILED;
        }

        case RD_AUTH_MSG_SUCCESS: {
            /* Authentication successful */
            ctx->authenticated = 1;
            ctx->session_token = malloc(msg_payload_len + 1);
            if (ctx->session_token) {
                memcpy(ctx->session_token, msg_payload, msg_payload_len);
                ctx->session_token[msg_payload_len] = '\0';
            }
            return RD_AUTH_SUCCESS;
        }

        case RD_AUTH_MSG_FAILURE: {
            return RD_AUTH_FAILED;
        }

        default:
            return RD_AUTH_FAILED;
    }
}