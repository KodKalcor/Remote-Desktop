#include "rd_protocol.h"
#include "rd_transport.h"
#include "rd_auth.h"
#include "rd_router.h"
#include "rd_screen.h"
#include "rd_input.h"
#include "rd_encode.h"
#include "rd_ai.h"
#include "rd_ai_tools.h"
#include "rd_service.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define DEFAULT_PORT 21117
#define SERVICE_NAME "RemoteDesktopHost"
#define DISPLAY_NAME "Remote Desktop Host Service"

/* Global state */
static rd_transport *g_transport = NULL;
static rd_router g_router;
static rd_auth_ctx *g_auth_ctx = NULL;
static rd_input_injector *g_injector = NULL;
static rd_ai_sdk *g_ai_sdk = NULL;
static rd_ai_session *g_ai_session = NULL;
static volatile int g_running = 1;

static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
    if (g_transport) rd_transport_stop(g_transport);
}

/* ---------------------------------------------------------------------------
 * Server message handlers
 * ------------------------------------------------------------------------- */

static int host_on_hello(rd_connection *conn, const rd_message_header *header,
                         const void *payload, void *user_data) {
    (void)conn; (void)header; (void)payload; (void)user_data;
    printf("Client HELLO received\n");
    return 0;
}

static int host_on_auth(rd_connection *conn, const rd_message_header *header,
                        const void *payload, void *user_data) {
    (void)user_data;
    if (!conn || !payload || !g_auth_ctx) return -1;

    void *response = NULL;
    uint32_t response_size = 0;
    rd_auth_result result = rd_auth_server_process(g_auth_ctx, payload,
                                                   header->payload_size,
                                                   &response, &response_size);
    if (response) {
        rd_connection_send(conn, RD_MSG_AUTH_RESPONSE, response, response_size);
        free(response);
    }
    if (result == RD_AUTH_SUCCESS) {
        conn->authenticated = 1;
        if (conn->router) rd_router_track_connection(conn->router, conn);
        printf("Client authenticated successfully\n");
    } else if (result == RD_AUTH_FAILED) {
        printf("Client authentication failed\n");
    }
    return 0;
}

static int host_on_input(rd_connection *conn, const rd_message_header *header,
                         const void *payload, void *user_data) {
    (void)conn; (void)user_data;
    if (!g_injector || !payload) return 0;

    /* The wire payload is one rd_input_event; reject truncated or oversized data. */
    if (header->payload_size != sizeof(rd_input_event)) {
        fprintf(stderr, "[HOST] Ignoring malformed input event (%u bytes)\n",
                header->payload_size);
        return 0;
    }

    rd_input_event event;
    memcpy(&event, payload, sizeof(event));
    if ((unsigned)event.type > (unsigned)RD_INPUT_TOUCH_MOVE) {
        fprintf(stderr, "[HOST] Ignoring unknown input event type %d\n", (int)event.type);
        return 0;
    }
    if (rd_input_inject(g_injector, &event) != 0) {
        fprintf(stderr, "[HOST] Input injection failed for type %d\n", (int)event.type);
    }
    return 0;
}

/* Append a string to the growing JSON response buffer. */
static int ai_response_append(char **buf, size_t *used, size_t *cap, const char *text) {
    size_t n = strlen(text);
    if (*used + n + 1 > *cap) {
        size_t new_cap = *cap;
        while (*used + n + 1 > new_cap) new_cap *= 2;
        char *grown = realloc(*buf, new_cap);
        if (!grown) return -1;
        *buf = grown;
        *cap = new_cap;
    }
    memcpy(*buf + *used, text, n + 1);
    *used += n;
    return 0;
}

static int host_on_ai_command(rd_connection *conn, const rd_message_header *header,
                              const void *payload, void *user_data) {
    (void)user_data;
    if (!conn || !payload || !g_ai_sdk || !g_ai_session) return -1;

    char *text = malloc((size_t)header->payload_size + 1);
    if (!text) return -1;
    memcpy(text, payload, header->payload_size);
    text[header->payload_size] = '\0';

    rd_ai_nl_result nl = {0};
    int rc = rd_ai_sdk_parse_natural_language(g_ai_sdk, text, &nl);
    free(text);

    if (rc == 0 && nl.tool_count > 0) {
        size_t cap = 4096;
        size_t used = 0;
        char *combined = malloc(cap);
        if (!combined) {
            rd_ai_nl_result_free(&nl);
            return -1;
        }
        combined[0] = '\0';

        int append_failed = ai_response_append(&combined, &used, &cap, "{\"results\":[");
        for (int i = 0; i < nl.tool_count && !append_failed; i++) {
            rd_ai_tool_result result = {0};
            rd_ai_sdk_execute_tool(g_ai_sdk, &nl.calls[i], &result);

            const char *payload_json = result.result ? result.result : "{}";
            append_failed = ai_response_append(&combined, &used, &cap, i ? "," : "") ||
                            ai_response_append(&combined, &used, &cap, payload_json);

            if (result.result) free(result.result);
            if (result.error) free(result.error);
        }
        if (!append_failed) {
            append_failed = ai_response_append(&combined, &used, &cap, "]}");
        }
        if (!append_failed) {
            rd_connection_send(conn, RD_MSG_AI_RESPONSE, combined, (uint32_t)strlen(combined) + 1);
        } else {
            const char *err = "AI response too large";
            rd_connection_send(conn, RD_MSG_AI_RESPONSE, err, (uint32_t)strlen(err) + 1);
        }
        free(combined);
    } else {
        const char *err = nl.explanation ? nl.explanation
                                         : "Could not parse AI command";
        rd_connection_send(conn, RD_MSG_AI_RESPONSE, err, (uint32_t)strlen(err) + 1);
    }
    rd_ai_nl_result_free(&nl);
    return 0;
}

static void host_on_connect(rd_connection *conn, void *user_data) {
    (void)user_data;
    printf("Client connected: %s\n", rd_transport_get_peer_addr(conn));
}

static void host_on_disconnect(rd_connection *conn, void *user_data) {
    (void)user_data;
    printf("Client disconnected: %s\n", rd_transport_get_peer_addr(conn));
}

static void host_on_error(rd_connection *conn, int error_code, void *user_data) {
    (void)conn; (void)user_data;
    fprintf(stderr, "Transport error: %d\n", error_code);
}

/* ---------------------------------------------------------------------------
 * Server mode
 * ------------------------------------------------------------------------- */

static int init_server_components(void) {
    /* Authentication context for demo password "password123". */
    char *hash = NULL, *salt = NULL;
    if (rd_auth_hash_password("password123", &hash, &salt) != 0 || !hash) {
        fprintf(stderr, "Failed to hash demo password\n");
        master_hash_failed:
        free(hash);
        free(salt);
        return -1;
    }

    g_auth_ctx = calloc(1, sizeof(rd_auth_ctx));
    if (!g_auth_ctx) goto master_hash_failed;
    rd_auth_password_config auth_config = {0};
    auth_config.password_hash = hash;
    rd_auth_init(g_auth_ctx, RD_AUTH_PASSWORD, &auth_config);
    free(hash);
    free(salt);

    /* Input injector */
    rd_input_config input_config = {0};
    input_config.enable_mouse = 1;
    input_config.enable_keyboard = 1;
    input_config.enable_touch = 0;
    input_config.coordinate_mode = 0;
    input_config.block_input = 0;
    g_injector = rd_input_create(&input_config);

    /* AI SDK */
    rd_ai_sdk_config ai_config = {0};
    ai_config.connection = NULL;
    ai_config.injector = g_injector;
    ai_config.capture = NULL;
    ai_config.require_confirmation = 0;
    ai_config.max_concurrent_tools = 4;
    g_ai_sdk = rd_ai_sdk_create(&ai_config);
    if (g_ai_sdk) {
        g_ai_session = rd_ai_session_create(g_ai_sdk);
    }
    return 0;
}

static void cleanup_server_components(void) {
    if (g_ai_session) {
        rd_ai_session_destroy(g_ai_session);
        g_ai_session = NULL;
    }
    if (g_ai_sdk) {
        rd_ai_sdk_destroy(g_ai_sdk);
        g_ai_sdk = NULL;
    }
    if (g_injector) {
        rd_input_destroy(g_injector);
        g_injector = NULL;
    }
    if (g_auth_ctx) {
        rd_auth_cleanup(g_auth_ctx);
        free(g_auth_ctx);
        g_auth_ctx = NULL;
    }
}

static int ensure_server_cert(const char *cert_file, const char *key_file) {
    FILE *cert = fopen(cert_file, "rb");
    if (cert) { fclose(cert); cert = NULL; }
    FILE *key = fopen(key_file, "rb");
    if (key) { fclose(key); key = NULL; }

    if (cert || key) {
        if (!cert && !key) return 0;
        fprintf(stderr, "TLS configuration incomplete: both %s and %s are required\n",
                cert_file, key_file);
        return -1;
    }

    printf("Generating self-signed TLS certificate (%s, %s)...\n", cert_file, key_file);
    fflush(stdout);
    if (rd_generate_self_signed_cert(cert_file, key_file, "RemoteDesktop") != 0) {
        fprintf(stderr, "Failed to generate self-signed certificate\n");
        return -1;
    }
    return 0;
}

static int run_server(int port) {
    if (init_server_components() != 0) {
        return 1;
    }

    rd_router_config router_config = {0};
    router_config.auth_ctx = g_auth_ctx;
    router_config.require_auth = 1;
    if (rd_router_init(&g_router, &router_config) != 0) {
        fprintf(stderr, "Failed to initialize router\n");
        cleanup_server_components();
        return 1;
    }
    rd_router_register_handler(&g_router, RD_MSG_HELLO, host_on_hello);
    rd_router_register_handler(&g_router, RD_MSG_AUTH, host_on_auth);
    rd_router_register_handler(&g_router, RD_MSG_INPUT, host_on_input);
    rd_router_register_handler(&g_router, RD_MSG_AI_COMMAND, host_on_ai_command);

    static const char *cert_file = "server.crt";
    static const char *key_file = "server.key";
    if (ensure_server_cert(cert_file, key_file) != 0) {
        cleanup_server_components();
        rd_router_cleanup(&g_router);
        return 1;
    }

    rd_transport_config config = {0};
    rd_transport_config_default(&config);
    config.port = (uint16_t)port;
    config.is_server = 1;
    config.use_tls = 1;
    config.cert_file = cert_file;
    config.key_file = key_file;
    config.on_connect = host_on_connect;
    config.on_disconnect = host_on_disconnect;
    config.on_error = host_on_error;

    g_transport = rd_transport_create(&config);
    if (!g_transport) {
        fprintf(stderr, "Failed to create server transport\n");
        cleanup_server_components();
        rd_router_cleanup(&g_router);
        return 1;
    }

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    g_running = 1;

    printf("Host running on port %d. Press Ctrl+C to stop.\n", port);
    fflush(stdout);

    rd_transport_start(g_transport, &g_router);
    rd_transport_destroy(g_transport);
    g_transport = NULL;
    cleanup_server_components();
    rd_router_cleanup(&g_router);
    printf("Host stopped\n");
    return 0;
}

/* ---------------------------------------------------------------------------
 * Service mode
 * ------------------------------------------------------------------------- */

static void service_ctrl_handler(int ctrl_code, void *user_data) {
    (void)user_data;
    if (ctrl_code == 0) {
        run_server(DEFAULT_PORT);
    } else if (ctrl_code == SERVICE_CONTROL_STOP || ctrl_code == SERVICE_CONTROL_SHUTDOWN) {
        g_running = 0;
        if (g_transport) rd_transport_stop(g_transport);
    }
}

static void service_main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    rd_service_set_ctrl_handler(SERVICE_NAME, service_ctrl_handler, NULL);
}

/* ---------------------------------------------------------------------------
 * Console mode
 * ------------------------------------------------------------------------- */

static int preview_loop(void) {
    printf("Remote Desktop Host - C11\n");
    printf("Status: ready; transport and screen capture are next modules.\n");

    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        rd_ai_command command;
        char result[768];
        if (rd_ai_parse(line, &command) == 0) {
            rd_ai_execute_preview(&command, result, sizeof(result));
        } else {
            snprintf(result, sizeof(result), "ERROR: unsupported AI command");
        }
        puts(result);
        fflush(stdout);
    }
    return 0;
}

int main(int argc, char *argv[]) {
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    /* Running under the Service Control Manager blocks here until stop. */
    rd_service_set_ctrl_handler(SERVICE_NAME, service_ctrl_handler, NULL);
    if (rd_service_run(argc, argv, service_main) == 0) {
        return 0;
    }

    int port = DEFAULT_PORT;
    int server_mode = 0;
    int install_service = 0;
    int uninstall_service = 0;
    int start_service = 0;
    int stop_service = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--server") == 0) {
            server_mode = 1;
        } else if (strcmp(argv[i], "--install") == 0) {
            install_service = 1;
        } else if (strcmp(argv[i], "--uninstall") == 0) {
            uninstall_service = 1;
        } else if (strcmp(argv[i], "--start") == 0) {
            start_service = 1;
        } else if (strcmp(argv[i], "--stop") == 0) {
            stop_service = 1;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [options]\n", argv[0]);
            printf("Options:\n");
            printf("  --server        Run the network host\n");
            printf("  --port N        Set listen port (default: %d)\n", DEFAULT_PORT);
            printf("  --install       Install as Windows service\n");
            printf("  --uninstall     Uninstall Windows service\n");
            printf("  --start         Start service\n");
            printf("  --stop          Stop service\n");
            printf("  --help          Show this help\n");
            printf("Without options, reads AI commands as JSON lines from stdin.\n");
            return 0;
        }
    }

    char exe_path[MAX_PATH];
    GetModuleFileNameA(NULL, exe_path, MAX_PATH);

    if (install_service) {
        int ret = rd_service_install(SERVICE_NAME, DISPLAY_NAME,
            "Remote Desktop Host Service", exe_path, "");
        printf("Service install: %s\n", ret == 0 ? "Success" : "Failed");
        return ret;
    }
    if (uninstall_service) {
        int ret = rd_service_uninstall(SERVICE_NAME);
        printf("Service uninstall: %s\n", ret == 0 ? "Success" : "Failed");
        return ret;
    }
    if (start_service) {
        int ret = rd_service_start(SERVICE_NAME);
        printf("Service start: %s\n", ret == 0 ? "Success" : "Failed");
        return ret;
    }
    if (stop_service) {
        int ret = rd_service_stop(SERVICE_NAME);
        printf("Service stop: %s\n", ret == 0 ? "Success" : "Failed");
        return ret;
    }

    if (server_mode) {
        return run_server(port);
    }
    return preview_loop();
}
