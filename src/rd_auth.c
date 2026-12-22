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

/* For Argon2id - using mbedTLS PBKDF2 as fallback */
#include <mbedtls/pkcs5.h>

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

    /* Generate session ID */
    generate_random_bytes(&ctx->session_id, sizeof(ctx->session_id));

    switch (method) {
        case RD_AUTH_PASSWORD: {
            const rd_auth_password_config *pc = (const rd_auth_password_config *)config;
            if (pc && pc->password_hash) {
                ctx->method_data = strdup(pc->password_hash);
                ctx->method_data_len = strlen(pc->password_hash);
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

    ret = mbedtls_pkcs5_pbkdf2_hmac(MBEDTLS_MD_SHA256,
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
    /* Parse hash format: $pbkdf2-sha256$iterations$salt$hash */
    if (!hash || !salt || !password) return -1;

    if (strncmp(hash, "$pbkdf2-sha256$", 15) != 0) return -1;

    const char *p = hash + 15;
    char *endptr;
    long iterations = strtol(p, &endptr, 10);
    if (endptr == p || *endptr != '$') return -1;
    p = endptr + 1;

    const char *salt_b64 = p;
    p = strchr(p, '$');
    if (!p) return -1;
    size_t salt_b64_len = p - salt_b64;
    p++;

    const char *hash_b64 = p;

    /* Decode salt */
    unsigned char salt_bin[16];
    size_t salt_len;
    if (mbedtls_base64_decode(salt_bin, sizeof(salt_bin), &salt_len,
                              (const unsigned char *)salt_b64, salt_b64_len) != 0) return -1;

    /* Decode expected hash */
    unsigned char expected_hash[32];
    size_t hash_len;
    if (mbedtls_base64_decode(expected_hash, sizeof(expected_hash), &hash_len,
                              (const unsigned char *)hash_b64, strlen(hash_b64)) != 0) return -1;

    /* Compute hash */
    unsigned char computed_hash[32];
    int ret = mbedtls_pkcs5_pbkdf2_hmac(MBEDTLS_MD_SHA256,
                                         (const unsigned char *)password, strlen(password),
                                         salt_bin, salt_len,
                                         (int)iterations, sizeof(computed_hash), computed_hash);
    if (ret != 0) return -1;

    /* Constant-time comparison */
    unsigned char diff = 0;
    for (size_t i = 0; i < hash_len; i++) {
        diff |= computed_hash[i] ^ expected_hash[i];
    }

    return diff == 0 ? 0 : -1;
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

    unsigned char prk[32];
    unsigned char okm[32];
    const char *info = "RemoteDesktop-SessionToken";

    /* Use session ID and method data as input key material */
    unsigned char ikm[64];
    memcpy(ikm, &ctx->session_id, 8);
    if (ctx->method_data && ctx->method_data_len > 0) {
        size_t copy_len = ctx->method_data_len > 56 ? 56 : ctx->method_data_len;
        memcpy(ikm + 8, ctx->method_data, copy_len);
    }

    int ret = mbedtls_hkdf(MBEDTLS_MD_SHA256,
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
            free(ctx->method_data);
            ctx->method_data = malloc(sizeof(challenge));
            if (!ctx->method_data) return RD_AUTH_FAILED;
            memcpy(ctx->method_data, challenge, sizeof(challenge));
            ctx->method_data_len = sizeof(challenge);

            return auth_msg_serialize(RD_AUTH_MSG_CHALLENGE, challenge, sizeof(challenge),
                                      response, response_size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
        }

        case RD_AUTH_MSG_RESPONSE: {
            /* Client response to challenge */
            if (ctx->method == RD_AUTH_PASSWORD) {
                /* Verify password using challenge-response */
                const char *client_response = (const char *)msg_payload;
                const char *stored_hash = (const char *)ctx->method_data;

                /* For password auth, the client sends HMAC(challenge, password_hash) */
                /* We verify by computing the same */
                unsigned char expected[32];
                mbedtls_md_context_t md_ctx;
                mbedtls_md_init(&md_ctx);
                mbedtls_md_setup(&md_ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
                mbedtls_md_hmac_starts(&md_ctx, (const unsigned char *)stored_hash, strlen(stored_hash));
                mbedtls_md_hmac_update(&md_ctx, ctx->method_data, ctx->method_data_len);
                mbedtls_md_hmac_finish(&md_ctx, expected);
                mbedtls_md_free(&md_ctx);

                if (msg_payload_len == 32 && memcmp(expected, msg_payload, 32) == 0) {
                    ctx->authenticated = 1;
                    rd_auth_compute_session_token(ctx, ctx->session_token = malloc(65), 65);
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
            /* Store challenge */
            free(ctx->method_data);
            ctx->method_data = malloc(msg_payload_len);
            if (!ctx->method_data) return RD_AUTH_FAILED;
            memcpy(ctx->method_data, msg_payload, msg_payload_len);
            ctx->method_data_len = msg_payload_len;

            if (ctx->method == RD_AUTH_PASSWORD) {
                /* Compute HMAC(challenge, password_hash) */
                const char *password_hash = ctx->method_data;  /* Actually stored in config */
                unsigned char hmac[32];
                mbedtls_md_context_t md_ctx;
                mbedtls_md_init(&md_ctx);
                mbedtls_md_setup(&md_ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
                mbedtls_md_hmac_starts(&md_ctx, (const unsigned char *)password_hash, strlen(password_hash));
                mbedtls_md_hmac_update(&md_ctx, msg_payload, msg_payload_len);
                mbedtls_md_hmac_finish(&md_ctx, hmac);
                mbedtls_md_free(&md_ctx);

                return auth_msg_serialize(RD_AUTH_MSG_RESPONSE, hmac, sizeof(hmac),
                                          response, response_size) == 0 ? RD_AUTH_PENDING : RD_AUTH_FAILED;
            } else if (ctx->method == RD_AUTH_KEY_PAIR) {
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