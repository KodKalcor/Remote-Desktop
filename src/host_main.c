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

#define DEFAULT_PORT 21117
#define SERVICE_NAME "RemoteDesktopHost"
#define DISPLAY_NAME "Remote Desktop Host Service"

/* Global state */
static rd_transport *g_transport = NULL;
static rd_router *g_router = NULL;
static rd_screen_capture *g_capture = NULL;
static rd_input_injector *g_injector = NULL;
static rd_encoder *g_encoder = NULL;
static rd_ai_sdk *g_ai_sdk = NULL;
static rd_ai_session *g_ai_session = NULL;
static int g_running = 1;
static int g_service_mode = 0;

/* Signal handler */
static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
    if (g_transport) rd_transport_stop(g_transport);
}

/* Service control handler */
static void service_ctrl_handler(int ctrl_code, void *user_data) {
    (void)user_data;
    switch (ctrl_code) {
        case 0:  /* Start */
            /* Already started in service_main */
            break;
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            g_running = 0;
            if (g_transport) rd_transport_stop(g_transport);
            break;
    }
}

/* Connection callback */
static void on_client_connected(rd_connection *conn, void *user_data) {
    (void)user_data;
    printf("Client connected: %s\n", rd_transport_get_peer_addr(conn));
    
    /* Start screen capture and encoding for this connection */
    if (g_capture && g_encoder) {
        rd_frame_info info;
        size_t buffer_size = 1920 * 1080 * 4;
        uint8_t *buffer = malloc(buffer_size);
        
        while (g_running && rd_connection_is_alive(conn)) {
            int ret = rd_screen_capture_frame(g_capture, &info, buffer, buffer_size);
            if (ret == 0) {
                rd_encoded_packet *packet = rd_encoder_encode(g_encoder, buffer, info.width, info.height, info.stride);
                if (packet) {
                    rd_message msg = {0};
                    msg.type = RD_MSG_SCREEN_FRAME;
                    msg.payload = packet->data;
                    msg.payload_size = packet->size;
                    rd_connection_send(conn, &msg);
                    rd_encoder_packet_free(packet);
                }
            }
            
            /* Control frame rate */
            Sleep(1000 / 30);  /* 30 FPS */
        }
        
        free(buffer);
    }
}

static void on_client_disconnected(rd_connection *conn, void *user_data) {
    (void)conn; (void)user_data;
    printf("Client disconnected\n");
}

static void on_client_message(rd_connection *conn, const rd_message *msg, void *user_data) {
    (void)user_data;
    
    switch (msg->type) {
        case RD_MSG_INPUT: {
            /* Forward input to injector */
            if (g_injector && msg->payload_size >= sizeof(rd_input_event)) {
                rd_input_event *event = (rd_input_event *)msg->payload;
                rd_input_inject(g_injector, event);
            }
            break;
        }
        case RD_MSG_AI_COMMAND: {
            /* Handle AI command: natural language -> tool calls -> execute */
            if (g_ai_sdk && g_ai_session) {
                const char *text = (const char *)msg->payload;
                rd_ai_nl_result nl = {0};
                if (rd_ai_sdk_parse_natural_language(g_ai_sdk, text, &nl) == 0 && nl.tool_count > 0) {
                    /* Execute each parsed tool call and build a combined response */
                    size_t cap = 4096;
                    char *combined = malloc(cap);
                    size_t used = 0;
                    used += (size_t)snprintf(combined + used, cap - used, "{\"results\":[");

                    for (int i = 0; i < nl.tool_count; i++) {
                        rd_ai_tool_result result = {0};
                        rd_ai_sdk_execute_tool(g_ai_sdk, &nl.calls[i], &result);

                        const char *payload = result.result ? result.result : "{}";
                        int n = snprintf(combined + used, cap - used, "%s%s",
                                         i ? "," : "", payload);
                        if (n > 0 && used + (size_t)n < cap) used += (size_t)n;

                        if (result.result) free(result.result);
                        if (result.error) free(result.error);
                    }

                    used += (size_t)snprintf(combined + used, cap - used, "]}");

                    rd_message resp = {0};
                    resp.type = RD_MSG_AI_RESPONSE;
                    resp.payload = combined;
                    resp.payload_size = strlen(combined);
                    rd_connection_send(conn, &resp);

                    free(combined);
                } else {
                    /* Unable to parse: report back */
                    const char *err = nl.explanation ? nl.explanation : "Could not parse AI command";
                    rd_message resp = {0};
                    resp.type = RD_MSG_AI_RESPONSE;
                    resp.payload = (void *)err;
                    resp.payload_size = strlen(err);
                    rd_connection_send(conn, &resp);
                }
                rd_ai_nl_result_free(&nl);
            }
            break;
        }
        case RD_MSG_CLIPBOARD: {
            /* Handle clipboard sync */
            break;
        }
        case RD_MSG_FILE_TRANSFER: {
            /* Handle file transfer */
            break;
        }
    }
}

/* Generate ID */
static void generate_id(char *buf, size_t size) {
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    srand((unsigned int)(counter.QuadPart ^ (counter.QuadPart >> 32)));
    
    for (size_t i = 0; i < size - 1; i++) {
        buf[i] = chars[rand() % (sizeof(chars) - 1)];
    }
    buf[size - 1] = '\0';
}

/* Initialize components */
static int init_components(void) {
    /* Create screen capture */
    rd_screen_config screen_config = {0};
    rd_screen_config_default(&screen_config);
    screen_config.use_dxgi = 1;
    screen_config.capture_cursor = 1;
    screen_config.target_fps = 30;
    g_capture = rd_screen_create(&screen_config);
    if (!g_capture) {
        fprintf(stderr, "Failed to create screen capture\n");
        return -1;
    }
    
    /* Create input injector */
    rd_input_config input_config = {0};
    rd_input_config_default(&input_config);
    input_config.enable_mouse = 1;
    input_config.enable_keyboard = 1;
    input_config.enable_touch = 0;
    input_config.absolute_mouse = 1;
    g_injector = rd_input_create(&input_config);
    if (!g_injector) {
        fprintf(stderr, "Failed to create input injector\n");
        return -1;
    }
    
    /* Create encoder */
    rd_encoder_config encoder_config = {0};
    rd_encoder_config_default(&encoder_config);
    encoder_config.width = 1920;
    encoder_config.height = 1080;
    encoder_config.fps = 30;
    encoder_config.bitrate = 5000000;
    encoder_config.preset = RD_ENC_PRESET_ULTRAFAST;
    encoder_config.profile = RD_ENC_PROFILE_BASELINE;
    encoder_config.tune = RD_ENC_TUNE_ZEROLATENCY;
    encoder_config.keyframe_interval = 30;
    g_encoder = rd_encoder_create(&encoder_config);
    if (!g_encoder) {
        fprintf(stderr, "Failed to create encoder (x264 not available?)\n");
        /* Continue without encoder for testing */
    }
    
    /* Create AI SDK */
    rd_ai_sdk_config ai_config = {0};
    ai_config.connection = NULL;
    ai_config.injector = g_injector;
    ai_config.capture = g_capture;
    ai_config.require_confirmation = 0;
    ai_config.max_concurrent_tools = 4;
    g_ai_sdk = rd_ai_sdk_create(&ai_config);
    if (!g_ai_sdk) {
        fprintf(stderr, "Failed to create AI SDK\n");
    }
    
    /* Create AI session */
    if (g_ai_sdk) {
        g_ai_session = rd_ai_session_create(g_ai_sdk);
    }
    
    return 0;
}

/* Cleanup components */
static void cleanup_components(void) {
    if (g_ai_session) rd_ai_session_destroy(g_ai_session);
    if (g_ai_sdk) rd_ai_sdk_destroy(g_ai_sdk);
    if (g_encoder) rd_encoder_destroy(g_encoder);
    if (g_injector) rd_input_destroy(g_injector);
    if (g_capture) rd_screen_destroy(g_capture);
    if (g_router) rd_router_destroy(g_router);
    if (g_transport) rd_transport_destroy(g_transport);
}

/* Service main */
static void service_main(int argc, char *argv[]) {
    g_service_mode = 1;
    printf("Starting Remote Desktop Host Service...\n");
    
    /* Set up service control handler */
    rd_service_set_ctrl_handler(SERVICE_NAME, service_ctrl_handler, NULL);
    
    /* Initialize components */
    if (init_components() != 0) {
        fprintf(stderr, "Failed to initialize components\n");
        rd_service_report_status(RD_SERVICE_STOPPED, 1, 0);
        return;
    }
    
    /* Create transport server */
    rd_transport_config config = {0};
    rd_transport_config_default(&config);
    config.port = DEFAULT_PORT;
    config.is_server = 1;
    config.use_tls = 1;
    config.cert_file = "server.crt";
    config.key_file = "server.key";
    
    g_transport = rd_transport_create(&config);
    if (!g_transport) {
        fprintf(stderr, "Failed to create transport\n");
        cleanup_components();
        rd_service_report_status(RD_SERVICE_STOPPED, 1, 0);
        return;
    }
    
    /* Set up router */
    g_router = rd_router_create();
    rd_router_set_callbacks(g_router, on_client_connected, on_client_disconnected, on_client_message, NULL);
    
    /* Start transport */
    if (rd_transport_start(g_transport, g_router) != 0) {
        fprintf(stderr, "Failed to start transport\n");
        cleanup_components();
        rd_service_report_status(RD_SERVICE_STOPPED, 1, 0);
        return;
    }
    
    printf("Host service running on port %d\n", DEFAULT_PORT);
    rd_service_report_status(RD_SERVICE_RUNNING, 0, 0);
    
    /* Main loop */
    while (g_running) {
        Sleep(1000);
    }
    
    /* Cleanup */
    cleanup_components();
    rd_service_report_status(RD_SERVICE_STOPPED, 0, 0);
    printf("Host service stopped\n");
}

/* Console main */
static int console_main(int argc, char *argv[]) {
    printf("Remote Desktop Host - C11\n");
    printf("==========================\n");
    
    /* Parse arguments */
    int port = DEFAULT_PORT;
    int install_service = 0;
    int uninstall_service = 0;
    int start_service = 0;
    int stop_service = 0;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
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
            printf("  --port N        Set listen port (default: %d)\n", DEFAULT_PORT);
            printf("  --install       Install as Windows service\n");
            printf("  --uninstall     Uninstall Windows service\n");
            printf("  --start         Start service\n");
            printf("  --stop          Stop service\n");
            printf("  --help          Show this help\n");
            return 0;
        }
    }
    
    /* Handle service operations */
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
    
    /* Set up signal handler */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    /* Initialize components */
    if (init_components() != 0) {
        fprintf(stderr, "Failed to initialize components\n");
        return 1;
    }
    
    /* Create transport server */
    rd_transport_config config = {0};
    rd_transport_config_default(&config);
    config.port = port;
    config.is_server = 1;
    config.use_tls = 1;
    config.cert_file = "server.crt";
    config.key_file = "server.key";
    
    g_transport = rd_transport_create(&config);
    if (!g_transport) {
        fprintf(stderr, "Failed to create transport\n");
        cleanup_components();
        return 1;
    }
    
    /* Set up router */
    g_router = rd_router_create();
    rd_router_set_callbacks(g_router, on_client_connected, on_client_disconnected, on_client_message, NULL);
    
    /* Start transport */
    if (rd_transport_start(g_transport, g_router) != 0) {
        fprintf(stderr, "Failed to start transport\n");
        cleanup_components();
        return 1;
    }
    
    printf("Host running on port %d. Press Ctrl+C to stop.\n", port);
    
    /* Main loop */
    while (g_running) {
        Sleep(1000);
    }
    
    /* Cleanup */
    cleanup_components();
    printf("Host stopped\n");
    return 0;
}

/* Main entry */
int main(int argc, char *argv[]) {
    /* Try running as service first */
    if (rd_service_run(argc, argv, service_main) == 0) {
        return 0;
    }
    
    /* Fall back to console mode */
    return console_main(argc, argv);
}