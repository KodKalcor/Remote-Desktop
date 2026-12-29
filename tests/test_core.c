#include "rd_ai.h"
#include "rd_auth.h"
#include "rd_encode.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        g_failures++; \
    } \
} while (0)

static void preview(const char *json, char *out, size_t out_size) {
    rd_ai_command command;
    if (rd_ai_parse(json, &command) != 0) {
        snprintf(out, out_size, "ERROR");
        return;
    }
    rd_ai_execute_preview(&command, out, out_size);
}

static void test_ai_parser(void) {
    char out[512];

    preview("{\"action\":\"type_text\",\"argument\":\"Hello!\"}", out, sizeof(out));
    CHECK(strcmp(out, "PREVIEW: type_text x=0 y=0 argument=Hello! (confirmation required)") == 0,
          "documented type_text preview");

    preview("{\"action\":\"move_mouse\",\"x\":400,\"y\":300}", out, sizeof(out));
    CHECK(strcmp(out, "PREVIEW: move_mouse x=400 y=300 argument= (confirmation required)") == 0,
          "documented move_mouse preview");

    /* Explicit action must win over action-like words inside arguments. */
    preview("{\"action\":\"type_text\",\"argument\":\"please click here\"}", out, sizeof(out));
    CHECK(strcmp(out, "PREVIEW: type_text x=0 y=0 argument=please click here (confirmation required)") == 0,
          "argument text does not change action");

    /* Nested tool-call arguments are parsed too. */
    preview("{\"tool_calls\":[{\"name\":\"move_mouse\",\"arguments\":{\"x\":12,\"y\":34}}]}",
            out, sizeof(out));
    CHECK(strcmp(out, "PREVIEW: move_mouse x=12 y=34 argument= (confirmation required)") == 0,
          "nested tool-call arguments");

    preview("{\"tool\":\"type_text\",\"arguments\":{\"text\":\"Hi there\"}}", out, sizeof(out));
    CHECK(strcmp(out, "PREVIEW: type_text x=0 y=0 argument=Hi there (confirmation required)") == 0,
          "explicit tool key with nested text");

    preview("{\"name\":\"unknown_tool\",\"arguments\":{\"text\":\"click\"}}", out, sizeof(out));
    CHECK(strcmp(out, "ERROR") == 0, "unknown explicit tool must not be guessed from arguments");
}

static int run_password_handshake(const char *password, const char *server_hash, int expect_success) {
    rd_auth_ctx client = {0};
    rd_auth_ctx server = {0};
    rd_auth_password_config client_config = {0};
    rd_auth_password_config server_config = {0};
    client_config.password = password;
    server_config.password_hash = server_hash;
    rd_auth_init(&client, RD_AUTH_PASSWORD, &client_config);
    rd_auth_init(&server, RD_AUTH_PASSWORD, &server_config);

    void *payload = NULL, *response = NULL;
    uint32_t payload_size = 0, response_size = 0;
    int ok = 1;

    rd_auth_result a = rd_auth_client_start(&client, &payload, &payload_size);
    if (a != RD_AUTH_PENDING || !payload) ok = 0;

    if (ok) {
        a = rd_auth_server_process(&server, payload, payload_size, &response, &response_size);
        if (a != RD_AUTH_PENDING || !response) ok = 0;
        free(payload);
        payload = response;
        payload_size = response_size;
        response = NULL;
        response_size = 0;
    }

    if (ok) {
        a = rd_auth_client_process(&client, payload, payload_size, &response, &response_size);
        if (a != RD_AUTH_PENDING || !response) ok = 0;
        free(payload);
        payload = response;
        payload_size = response_size;
        response = NULL;
        response_size = 0;
    }

    if (ok) {
        a = rd_auth_server_process(&server, payload, payload_size, &response, &response_size);
        if (expect_success) {
            if (a != RD_AUTH_SUCCESS || !response) ok = 0;
        } else {
            if (a != RD_AUTH_FAILED) ok = 0;
        }
        free(payload);
        payload = response;
        payload_size = response_size;
        response = NULL;
        response_size = 0;
    }

    if (ok && expect_success) {
        a = rd_auth_client_process(&client, payload, payload_size, &response, &response_size);
        if (a != RD_AUTH_SUCCESS || !client.authenticated || !client.session_token) ok = 0;
        if (ok && strlen(client.session_token) != 64) ok = 0;
    }

    free(payload);
    free(response);
    rd_auth_cleanup(&client);
    rd_auth_cleanup(&server);
    return ok;
}

static void test_password_auth(void) {
    char *hash = NULL, *salt = NULL;
    CHECK(rd_auth_hash_password("password123", &hash, &salt) == 0 && hash != NULL, "hash password");
    if (!hash) return;

    CHECK(rd_auth_verify_password("password123", hash, salt) == 0, "verify correct password");
    CHECK(rd_auth_verify_password("wrong", hash, salt) != 0, "reject wrong password");
    CHECK(run_password_handshake("password123", hash, 1), "password auth handshake succeeds");
    CHECK(run_password_handshake("wrong", hash, 0), "wrong password handshake fails");

    free(hash);
    free(salt);
}

static void test_raw_frames(void) {
    rd_encoder_config enc_cfg = {.codec = RD_CODEC_RAW, .width = 2, .height = 2};
    rd_decoder_config dec_cfg = {.codec = RD_CODEC_RAW, .width = 2, .height = 2,
                                 .output_format = RD_FRAME_BGRA32};
    rd_encoder *encoder = rd_encoder_create(&enc_cfg);
    rd_decoder *decoder = rd_decoder_create(&dec_cfg);
    CHECK(encoder && decoder, "raw codec init");
    const uint8_t padded[] = {0,1,2,3,4,5,6,7, 42,42,42,42, 8,9,10,11,12,13,14,15};
    const uint8_t flat[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    CHECK(!rd_encoder_encode(encoder, flat, 2, 2, 7), "reject short rows");
    CHECK(!rd_encoder_encode(encoder, flat, 2, 2, -8), "reject negative stride");
    CHECK(!rd_encoder_encode(encoder, flat, INT_MAX, 2, 8), "reject oversized frames");
    rd_encoded_packet *one = rd_encoder_encode(encoder, padded, 2, 2, 12);
    rd_encoded_packet *two = rd_encoder_encode(encoder, flat, 2, 2, 0);
    CHECK(one && one->size == sizeof(flat) && !memcmp(one->data, flat, sizeof(flat)), "skip padding");
    CHECK(two && two->size == sizeof(flat) && !memcmp(two->data, flat, sizeof(flat)), "tight stride");
    rd_frame_info info = {};
    uint8_t *pixels = nullptr;
    size_t size = 0;
    CHECK(rd_decoder_decode(decoder, flat, sizeof(flat)-1, &info, &pixels, &size) < 0, "partial frame");
    CHECK(!rd_decoder_decode(decoder, flat, sizeof(flat), &info, &pixels, &size) &&
          pixels && size == sizeof(flat) && !memcmp(pixels, flat, size), "decoded pixels");
    CHECK(info.stride == 8 && info.frame_number == 0 && !info.dirty_rect_count, "frame metadata");
    CHECK(!rd_decoder_decode(decoder, flat, sizeof(flat), &info, &pixels, &size) &&
          info.frame_number == 1, "consecutive frames");
    rd_packet_free(one);
    rd_packet_free(two);
    rd_encoder_destroy(encoder);
    rd_decoder_destroy(decoder);
    enc_cfg.width = INT_MAX;
    dec_cfg.height = -1;
    CHECK(!rd_encoder_create(&enc_cfg), "invalid encoder size");
    CHECK(!rd_decoder_create(&dec_cfg), "invalid decoder size");
}

int main(void) {
    test_ai_parser();
    test_password_auth();
    test_raw_frames();

    if (g_failures) {
        fprintf(stderr, "%d test(s) failed\n", g_failures);
        return 1;
    }
    printf("All core tests passed\n");
    return 0;
}
