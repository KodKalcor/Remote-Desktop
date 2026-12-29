#include "rd_transport.h"
#include "rd_router.h"
#ifdef _WIN32
#include <ws2tcpip.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>

/* Internal transport structure */
struct rd_transport {
    rd_transport_config config;
    rd_server *server;
    rd_connection *connection;
    rd_router *router;
    int is_server;
};

/* mbedTLS includes */
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/error.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/debug.h>

/* Internal TLS context */
#include "rd_pair.h"
struct rd_tls_ctx {
    rd_pair keys;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cacert;
    mbedtls_x509_crt cert;
    mbedtls_pk_context pkey;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    int is_server;
    int handshake_done;
};

/* Server structure */
struct rd_server {
    rd_socket_t listen_socket;
    uint64_t relay_seen_ms;
    rd_transport_config config;
    rd_connection **connections;
    size_t max_connections;
    size_t connection_count;
    int running;
    fd_set read_fds;
    fd_set write_fds;
};

static int g_transport_initialized = 0;
static int g_winsock_initialized = 0;

/* Forward declarations */
static int tls_init_server(rd_tls_ctx *tls, const rd_transport_config *config);
static int tls_init_client(rd_tls_ctx *tls, const rd_transport_config *config);
static void tls_free(rd_tls_ctx *tls);
static int tls_handshake(rd_connection *conn);
static int tls_recv(rd_tls_ctx *tls, void *data, size_t len);
static int tls_pending(rd_tls_ctx *tls);

static rd_socket_t socket_create_server(const char *bind_addr, uint16_t port);
static int socket_accept(rd_socket_t listen_sock, rd_socket_t *client_sock);
static int socket_connect(const char *host, uint16_t port, rd_socket_t *sock);
static int socket_set_nonblocking(rd_socket_t sock);
static void socket_close(rd_socket_t sock);

static rd_connection *connection_create(rd_socket_t sock, rd_tls_ctx *tls);
static void connection_destroy(rd_connection *conn);
static int connection_do_handshake(rd_connection *conn);
static int connection_process_messages(rd_connection *conn);
static int flush_output(rd_connection *conn);
typedef struct rd_packet {
    struct rd_packet *next;
    size_t size, offset;
    uint8_t bytes[];
} rd_packet;
void rd_server_stop(rd_server *server);

int rd_transport_init(void) {
    if (g_transport_initialized) return 0;

#ifdef _WIN32
    WSADATA wsa;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (result != 0) {
        fprintf(stderr, "WSAStartup failed: %d\n", result);
        return -1;
    }
    g_winsock_initialized = 1;
#endif

    g_transport_initialized = 1;
    return 0;
}

void rd_transport_cleanup(void) {
    if (!g_transport_initialized) return;

#ifdef _WIN32
    if (g_winsock_initialized) {
        WSACleanup();
        g_winsock_initialized = 0;
    }
#endif

    g_transport_initialized = 0;
}

/* Password modes authenticate both peers. Request mode uses ephemeral TLS
 * with a channel code and always requires explicit approval in the host UI. */
static int tls_pair(rd_tls_ctx *tls, const rd_transport_config *cfg) {
    static const char *current[]={RD_MOBILE11,RD_MOBILE6,RD_PHONE_PROTOCOL,RD_WIN11,RD_WIN9,RD_WIN8,RD_WIN7,RD_WIN6,RD_PORT11,RD_PORT6,"rd3-switch",RD_LOGIN_PROTOCOL,RD_DISPLAY_PROTOCOL,NULL};
    static const char *legacy[]={RD_MOBILE11,RD_MOBILE6,RD_PHONE_PROTOCOL,RD_WIN7,RD_WIN6,RD_PORT11,RD_PORT6,"rd3-switch",RD_LOGIN_PROTOCOL,RD_DISPLAY_PROTOCOL,NULL};
    const char **protocols=cfg->device_protocol?current:legacy;
    if(mbedtls_ssl_conf_alpn_protocols(&tls->conf,protocols+(tls->is_server?0:3)))return -1;

    static const int suites[] = { MBEDTLS_TLS_ECDHE_PSK_WITH_CHACHA20_POLY1305_SHA256, 0 };
    mbedtls_ssl_conf_min_tls_version(&tls->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&tls->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_ciphersuites(&tls->conf, suites);
    if(tls->is_server) {
        memcpy(tls->keys.temporary,cfg->pairing_key,16);
        tls->keys.allow_request=cfg->allow_requests;
        if(cfg->personal_key){
            memcpy(tls->keys.personal,cfg->personal_key,16);
            tls->keys.has_personal=1;
        }
        mbedtls_ssl_conf_psk_cb(&tls->conf,rd_select_key,&tls->keys);
    } else {
        tls->keys.method=cfg->login_method;
        if(rd_pair_client(&tls->conf,cfg->login_method,cfg->pairing_key))return -1;
    }
    return mbedtls_ssl_setup(&tls->ssl, &tls->conf);
}

int rd_login_method(const rd_connection *c) {
    return c&&c->tls?c->tls->keys.method:-1;
}
int rd_agent_peer(const rd_connection *c){
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return p&&(!strcmp(p,RD_WIN11)||!strcmp(p,RD_WIN9));
}
int rd_device_peer(const rd_connection *c){
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_agent_peer(c)||(p&&!strcmp(p,RD_WIN8));
}
int rd_device_channel(rd_connection *c,unsigned char out[32]){
    static const char label[]="EXPORTER-RemoteDesktop-viewer-device-v1";
    if(!rd_device_peer(c))return -1;
    return mbedtls_ssl_export_keying_material(&c->tls->ssl,out,32,label,sizeof(label)-1,NULL,0,0);
}
int rd_resume_peer(const rd_connection *c){
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_device_peer(c)||(p&&!strcmp(p,RD_WIN7));
}
int rd_windows_peer(const rd_connection *c){
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_resume_peer(c)||(p&&!strcmp(p,RD_WIN6));
}
int rd_fast_peer(const rd_connection *c){
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_windows_peer(c)||(p&&(!strcmp(p,RD_PORT11)||!strcmp(p,RD_MOBILE11)||!strcmp(p,RD_PORT6)||!strcmp(p,RD_MOBILE6)));
}
int rd_switch_ack_peer(const rd_connection *c) {
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return p&&(!strcmp(p,RD_WIN11)||!strcmp(p,RD_MOBILE11)||!strcmp(p,RD_PORT11));
}
int rd_can_switch(const rd_connection *c) {
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_switch_ack_peer(c)||rd_windows_peer(c)||(p&&!strcmp(p,"rd3-switch"));
}
int rd_phone_peer(const rd_connection *c) {
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return p&&(!strcmp(p,RD_PHONE_PROTOCOL)||!strcmp(p,RD_MOBILE6)||!strcmp(p,RD_MOBILE11));
}
int rd_login_supported(const rd_connection *c) {
    const char *p=c&&c->tls?mbedtls_ssl_get_alpn_protocol(&c->tls->ssl):NULL;
    return rd_fast_peer(c)||rd_phone_peer(c)||rd_can_switch(c)||(p&&!strcmp(p,RD_LOGIN_PROTOCOL));
}
int rd_login_code(rd_connection *c,char code[10]) {
    if(rd_login_method(c)!=RD_REQUEST)return -1;
    return rd_pair_code(&c->tls->ssl,code);
}
int rd_connection_displays(const rd_connection *conn) {
    return conn && conn->tls && mbedtls_ssl_get_alpn_protocol(&conn->tls->ssl)!=NULL;
}

/* TLS Server initialization */
static int tls_init_server(rd_tls_ctx *tls, const rd_transport_config *config) {
    int ret;
    const char *pers = "rd_server";

    mbedtls_ssl_init(&tls->ssl);
    mbedtls_ssl_config_init(&tls->conf);
    mbedtls_x509_crt_init(&tls->cacert);
    mbedtls_x509_crt_init(&tls->cert);
    mbedtls_pk_init(&tls->pkey);
    mbedtls_entropy_init(&tls->entropy);
    mbedtls_ctr_drbg_init(&tls->ctr_drbg);

    tls->is_server = 1;
    tls->handshake_done = 0;

    if ((ret = mbedtls_ctr_drbg_seed(&tls->ctr_drbg, mbedtls_entropy_func, &tls->entropy,
                                     (const unsigned char *)pers, strlen(pers))) != 0) {
        fprintf(stderr, "mbedtls_ctr_drbg_seed failed: %d\n", ret);
        return ret;
    }

    /* Load CA cert if provided */
    if (config->ca_file) {
        if ((ret = mbedtls_x509_crt_parse_file(&tls->cacert, config->ca_file)) != 0) {
            fprintf(stderr, "mbedtls_x509_crt_parse_file(ca) failed: %d\n", ret);
            return ret;
        }
    }

    /* Load server certificate */
    if (config->cert_file) {
        if ((ret = mbedtls_x509_crt_parse_file(&tls->cert, config->cert_file)) != 0) {
            fprintf(stderr, "mbedtls_x509_crt_parse_file(cert) failed: %d\n", ret);
            return ret;
        }
    }

    /* Load private key */
    if (config->key_file) {
        if ((ret = mbedtls_pk_parse_keyfile(&tls->pkey, config->key_file, NULL, NULL, NULL)) != 0) {
            fprintf(stderr, "mbedtls_pk_parse_keyfile failed: %d\n", ret);
            return ret;
        }
    }

    /* Setup SSL config */
    if ((ret = mbedtls_ssl_config_defaults(&tls->conf,
            MBEDTLS_SSL_IS_SERVER,
            MBEDTLS_SSL_TRANSPORT_STREAM,
            MBEDTLS_SSL_PRESET_DEFAULT)) != 0) {
        fprintf(stderr, "mbedtls_ssl_config_defaults failed: %d\n", ret);
        return ret;
    }

    mbedtls_ssl_conf_rng(&tls->conf, mbedtls_ctr_drbg_random, &tls->ctr_drbg);
    if (config->pairing_key) return tls_pair(tls, config);
    mbedtls_ssl_conf_ca_chain(&tls->conf, &tls->cacert, NULL);

    if (config->verify_peer) {
        mbedtls_ssl_conf_authmode(&tls->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    } else {
        mbedtls_ssl_conf_authmode(&tls->conf, MBEDTLS_SSL_VERIFY_NONE);
    }

    if ((ret = mbedtls_ssl_conf_own_cert(&tls->conf, &tls->cert, &tls->pkey)) != 0) {
        fprintf(stderr, "mbedtls_ssl_conf_own_cert failed: %d\n", ret);
        return ret;
    }

    if ((ret = mbedtls_ssl_setup(&tls->ssl, &tls->conf)) != 0) {
        fprintf(stderr, "mbedtls_ssl_setup failed: %d\n", ret);
        return ret;
    }

    return 0;
}

/* TLS Client initialization */
static int tls_init_client(rd_tls_ctx *tls, const rd_transport_config *config) {
    int ret;
    const char *pers = "rd_client";

    mbedtls_ssl_init(&tls->ssl);
    mbedtls_ssl_config_init(&tls->conf);
    mbedtls_x509_crt_init(&tls->cacert);
    mbedtls_x509_crt_init(&tls->cert);
    mbedtls_pk_init(&tls->pkey);
    mbedtls_entropy_init(&tls->entropy);
    mbedtls_ctr_drbg_init(&tls->ctr_drbg);

    tls->is_server = 0;
    tls->handshake_done = 0;

    if ((ret = mbedtls_ctr_drbg_seed(&tls->ctr_drbg, mbedtls_entropy_func, &tls->entropy,
                                     (const unsigned char *)pers, strlen(pers))) != 0) {
        fprintf(stderr, "mbedtls_ctr_drbg_seed failed: %d\n", ret);
        return ret;
    }

    /* Load CA cert for verification */
    if (config->ca_file) {
        if ((ret = mbedtls_x509_crt_parse_file(&tls->cacert, config->ca_file)) != 0) {
            fprintf(stderr, "mbedtls_x509_crt_parse_file(ca) failed: %d\n", ret);
            return ret;
        }
    }

    /* Load client certificate if provided */
    if (config->cert_file) {
        if ((ret = mbedtls_x509_crt_parse_file(&tls->cert, config->cert_file)) != 0) {
            fprintf(stderr, "mbedtls_x509_crt_parse_file(cert) failed: %d\n", ret);
            return ret;
        }
    }

    if (config->key_file) {
        if ((ret = mbedtls_pk_parse_keyfile(&tls->pkey, config->key_file, NULL, NULL, NULL)) != 0) {
            fprintf(stderr, "mbedtls_pk_parse_keyfile failed: %d\n", ret);
            return ret;
        }
    }

    if ((ret = mbedtls_ssl_config_defaults(&tls->conf,
            MBEDTLS_SSL_IS_CLIENT,
            MBEDTLS_SSL_TRANSPORT_STREAM,
            MBEDTLS_SSL_PRESET_DEFAULT)) != 0) {
        fprintf(stderr, "mbedtls_ssl_config_defaults failed: %d\n", ret);
        return ret;
    }

    mbedtls_ssl_conf_rng(&tls->conf, mbedtls_ctr_drbg_random, &tls->ctr_drbg);
    if (config->pairing_key) return tls_pair(tls, config);
    mbedtls_ssl_conf_ca_chain(&tls->conf, &tls->cacert, NULL);

    if (config->verify_peer) {
        mbedtls_ssl_conf_authmode(&tls->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    } else {
        mbedtls_ssl_conf_authmode(&tls->conf, MBEDTLS_SSL_VERIFY_NONE);
    }

    if (config->cert_file && config->key_file) {
        if ((ret = mbedtls_ssl_conf_own_cert(&tls->conf, &tls->cert, &tls->pkey)) != 0) {
            fprintf(stderr, "mbedtls_ssl_conf_own_cert failed: %d\n", ret);
            return ret;
        }
    }

    if ((ret = mbedtls_ssl_setup(&tls->ssl, &tls->conf)) != 0) {
        fprintf(stderr, "mbedtls_ssl_setup failed: %d\n", ret);
        return ret;
    }

    return 0;
}

static void tls_free(rd_tls_ctx *tls) {
    if (!tls) return;
    SecureZeroMemory(&tls->keys,sizeof(tls->keys));
    mbedtls_ssl_free(&tls->ssl);
    mbedtls_ssl_config_free(&tls->conf);
    mbedtls_x509_crt_free(&tls->cacert);
    mbedtls_x509_crt_free(&tls->cert);
    mbedtls_pk_free(&tls->pkey);
    mbedtls_entropy_free(&tls->entropy);
    mbedtls_ctr_drbg_free(&tls->ctr_drbg);
}

static int tls_handshake(rd_connection *conn) {
    if (!conn || !conn->tls) return -1;

    int ret = mbedtls_ssl_handshake(&conn->tls->ssl);
    if (ret == 0) {
        conn->tls->handshake_done = 1;
        conn->state = RD_CONN_CONNECTED;
        return 0;
    } else if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        return 1; /* Need more data */
    } else {
        char buf[256];
        mbedtls_strerror(ret, buf, sizeof(buf));
        fprintf(stderr, "TLS handshake failed: %s\n", buf);
        return -1;
    }
}

/* Wait until a socket is readable (for_write == 0) or writable (for_write != 0). */
static int socket_wait_ready(rd_socket_t sock, int for_write, int timeout_ms) {
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(sock, &fds);

    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    fd_set errors=fds;
    int ret = select((int)sock + 1,
                     for_write ? NULL : &fds,
                     for_write ? &fds : NULL,
                     &errors, &tv);
    if(ret>0 && FD_ISSET(sock,&errors))return -1;
    if (ret < 0) {
#ifdef _WIN32
        return WSAGetLastError() == WSAEINTR ? 0 : -1;
#else
        return errno == EINTR ? 0 : -1;
#endif
    }
    return ret;
}

/* Block (with a timeout) until all bytes are handed to the socket/TLS layer. */
static int connection_send_all(rd_connection *conn, const void *data, size_t len) {
    const unsigned char *p = (const unsigned char *)data;
    size_t sent = 0;

    ULONGLONG start = GetTickCount64();
    while (sent < len) {
        if (GetTickCount64() - start > 10000) return -1;
        if (conn->tls && conn->tls->handshake_done) {
            int ret = mbedtls_ssl_write(&conn->tls->ssl, p + sent, len - sent);
            if (ret > 0) {
                sent += (size_t)ret;
                continue;
            }
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if (socket_wait_ready(conn->socket, ret == MBEDTLS_ERR_SSL_WANT_WRITE, 5000) <= 0) {
                    return -1;
                }
                continue;
            }
            char buf[256];
            mbedtls_strerror(ret, buf, sizeof(buf));
            fprintf(stderr, "TLS write failed: %s\n", buf);
            return -1;
        }

        int ret = send(conn->socket, (const char *)(p + sent), (int)(len - sent), 0);
        if (ret > 0) {
            sent += (size_t)ret;
            continue;
        }
        if (ret == RD_SOCKET_ERROR) {
#ifdef _WIN32
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) {
#else
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
#endif
                if (socket_wait_ready(conn->socket, 1, 5000) <= 0) {
                    return -1;
                }
                continue;
            }
        }
        return -1;
    }
    return 0;
}

static int tls_recv(rd_tls_ctx *tls, void *data, size_t len) {
    if (!tls || !tls->handshake_done) return -1;
    int ret = mbedtls_ssl_read(&tls->ssl, (unsigned char *)data, len);
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
        return -2; /* No complete TLS record yet; caller should wait */
    }
    if (ret < 0) {
        if (ret != MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
            char buf[256];
            mbedtls_strerror(ret, buf, sizeof(buf));
            fprintf(stderr, "TLS read failed: %s\n", buf);
        }
        return -1;
    }
    return ret > 0 ? ret : -1;
}

static int tls_pending(rd_tls_ctx *tls) {
    if (!tls || !tls->handshake_done) return 0;
    return mbedtls_ssl_get_bytes_avail(&tls->ssl);
}

/* Socket operations */
static rd_socket_t socket_create_server(const char *bind_addr, uint16_t port) {
    rd_socket_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == RD_SOCKET_INVALID) {
        fprintf(stderr, "socket() failed\n");
        return -1;
    }

    int opt = 1;
#ifdef _WIN32
    setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&opt, sizeof(opt));
#else
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
#endif

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (bind_addr && strlen(bind_addr) > 0) {
        addr.sin_addr.s_addr = inet_addr(bind_addr);
    } else {
        addr.sin_addr.s_addr = INADDR_ANY;
    }

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) == RD_SOCKET_ERROR) {
        fprintf(stderr, "bind() failed\n");
        socket_close(sock);
        return -1;
    }

    if (listen(sock, SOMAXCONN) == RD_SOCKET_ERROR) {
        fprintf(stderr, "listen() failed\n");
        socket_close(sock);
        return -1;
    }

    return sock;
}

static int socket_accept(rd_socket_t listen_sock, rd_socket_t *client_sock) {
    struct sockaddr_in client_addr;
#ifdef _WIN32
    int addr_len = (int)sizeof(client_addr);
#else
    socklen_t addr_len = sizeof(client_addr);
#endif
    *client_sock = accept(listen_sock, (struct sockaddr *)&client_addr, &addr_len);
    if (*client_sock == RD_SOCKET_INVALID) {
        return -1;
    }
    return 0;
}

static int connect_address(rd_socket_t s, const struct addrinfo *addr, int timeout_ms) {
    if (socket_set_nonblocking(s))return -1;
    if (connect(s,addr->ai_addr,(int)addr->ai_addrlen)==RD_SOCKET_ERROR) {
#ifdef _WIN32
        int err = WSAGetLastError();
        if (err!=WSAEWOULDBLOCK && err!=WSAEINPROGRESS)return -1;
        int n=sizeof(int);
#else
        if (errno!=EINPROGRESS && errno!=EWOULDBLOCK)return -1;
        socklen_t n=sizeof(int);
#endif
        int status=0;
        if(socket_wait_ready(s,1,timeout_ms)<=0 ||
           getsockopt(s,SOL_SOCKET,SO_ERROR,(char *)&status,&n) || status)return -1;
    }
    return 0;
}

static int socket_connect(const char *host, uint16_t port, rd_socket_t *sock) {
    struct addrinfo hints={0},*addresses=NULL;
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_protocol=IPPROTO_TCP;
    char service[6];
    snprintf(service,sizeof(service),"%u",port);
    *sock=RD_SOCKET_INVALID;
    if(!host || getaddrinfo(host,service,&hints,&addresses))return -1;
    uint64_t deadline=GetTickCount64()+6000;
    for (struct addrinfo *addr=addresses;addr;addr=addr->ai_next) {
        uint64_t now=GetTickCount64();
        if(now>=deadline)break;
        int timeout=(int)(deadline-now);
        if(addr->ai_next && timeout>2000)timeout=2000;
        rd_socket_t s=socket(addr->ai_family,addr->ai_socktype,addr->ai_protocol);
        if(s==RD_SOCKET_INVALID)continue;
        if(!connect_address(s,addr,timeout)) {
            *sock=s;
            break;
        }
        socket_close(s);
    }
    freeaddrinfo(addresses);
    return *sock==RD_SOCKET_INVALID?-1:0;
}

static int socket_set_nonblocking(rd_socket_t sock) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(sock, FIONBIO, &mode);
#else
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags == -1) return -1;
    return fcntl(sock, F_SETFL, flags | O_NONBLOCK);
#endif
}

static void socket_close(rd_socket_t sock) {
    if (sock != RD_SOCKET_INVALID) {
#ifdef _WIN32
        closesocket(sock);
#else
        close(sock);
#endif
    }
}

/* Connection management */
static void connection_get_peer_addr(rd_socket_t sock, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0) return;
    buf[0] = '\0';
    struct sockaddr_storage peer;
#ifdef _WIN32
    int len = (int)sizeof(peer);
#else
    socklen_t len = sizeof(peer);
#endif
    if (getpeername(sock, (struct sockaddr *)&peer, &len) == 0) {
        char ip[INET6_ADDRSTRLEN+12],port[6];
        if(!getnameinfo((struct sockaddr*)&peer,len,ip,sizeof(ip),port,sizeof(port),
                        NI_NUMERICHOST|NI_NUMERICSERV))
            snprintf(buf,buf_size,peer.ss_family==AF_INET6?"[%s]:%s":"%s:%s",ip,port);
    }
}

static rd_connection *connection_create(rd_socket_t sock, rd_tls_ctx *tls) {
    rd_connection *conn = calloc(1, sizeof(rd_connection));
    if (!conn) return NULL;

    int one = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    conn->accepted_ms = GetTickCount64();
    conn->socket = sock;
    conn->tls = tls;
    conn->state = tls ? RD_CONN_HANDSHAKE : RD_CONN_CONNECTED;
    conn->recv_buffer_capacity = 16384;
    conn->recv_buffer = malloc(conn->recv_buffer_capacity);
    conn->next_message_id = 1;
    connection_get_peer_addr(sock, conn->peer_addr, sizeof(conn->peer_addr));

    if (!conn->recv_buffer) {
        free(conn);
        return NULL;
    }

    return conn;
}

static void connection_destroy(rd_connection *conn) {
    if (!conn) return;
    if (conn->tls) {
        tls_free(conn->tls);
        free(conn->tls);
    }
    socket_close(conn->socket);
    while (conn->head) {
        rd_packet *packet=conn->head;
        conn->head=packet->next;
        free(packet);
    }
    free(conn->recv_buffer);
    free(conn);
}

static int connection_do_handshake(rd_connection *conn) {
    if (!conn->tls) return -1;

    /* Set socket as bio for mbedTLS */
    mbedtls_ssl_set_bio(&conn->tls->ssl, &conn->socket,
                        mbedtls_net_send, mbedtls_net_recv, NULL);

    return tls_handshake(conn);
}

static int connection_process_messages(rd_connection *conn) {
    if (!conn || conn->state != RD_CONN_CONNECTED) return 0;

    size_t space = conn->recv_buffer_capacity - conn->recv_buffer_size;
    if (space == 0) return -1;
    int bytes_read = 0;

    if (conn->tls) {
        if (!conn->tls->handshake_done) return 0;

        if (tls_pending(conn->tls) > 0) {
            bytes_read = tls_recv(conn->tls,
                conn->recv_buffer + conn->recv_buffer_size, space);
        } else {
            int ready = socket_wait_ready(conn->socket, 0, 0);
            if (ready < 0) return -1;
            if (ready == 0) return 0; /* No data available yet */
            bytes_read = tls_recv(conn->tls,
                conn->recv_buffer + conn->recv_buffer_size, space);
        }

        if (bytes_read == -2) {
            return 0; /* Non-blocking TLS read needs more socket data */
        }
        if (bytes_read <= 0) {
            return -1; /* Peer closed or TLS error */
        }
    } else {
        int ready = socket_wait_ready(conn->socket, 0, 0);
        if (ready < 0) return -1;
        if (ready == 0) return 0; /* No data available yet */

        bytes_read = recv(conn->socket,
            (char *)conn->recv_buffer + conn->recv_buffer_size, (int)space, 0);
        if (bytes_read == 0) return -1; /* Peer closed */
        if (bytes_read < 0) {
#ifdef _WIN32
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) return 0;
#else
            if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
#endif
            return -1;
        }
    }

    conn->recv_buffer_size += (size_t)bytes_read;

    /* Process complete messages */
    while (conn->recv_buffer_size >= sizeof(rd_message_header)) {
        rd_message_header header;
        memcpy(&header, conn->recv_buffer, sizeof(header));
        header.payload_size = ntohl(header.payload_size);
        header.type = ntohs(header.type);
        header.version = ntohs(header.version);

        if (header.version != RD_PROTOCOL_VERSION ||
            header.payload_size > RD_MAX_PAYLOAD) {
            fprintf(stderr, "Invalid message header\n");
            return -1;
        }

        size_t total_size = sizeof(rd_message_header) + header.payload_size;
        if (total_size > conn->recv_buffer_capacity) {
            uint8_t *grown = realloc(conn->recv_buffer, total_size);
            if (!grown) return -1;
            conn->recv_buffer = grown;
            conn->recv_buffer_capacity = total_size;
        }

        if (conn->recv_buffer_size < total_size) {
            break; /* Need more data */
        }

        /* Call message callback */
        void *payload = conn->recv_buffer + sizeof(rd_message_header);
        int dispatch_ret = 0;
        if (conn->on_message) {
            dispatch_ret = conn->on_message(conn, &header, payload, conn->callback_user_data);
        }

        /* Move remaining data to front */
        size_t msg_size = total_size;
        memmove(conn->recv_buffer, conn->recv_buffer + msg_size,
                conn->recv_buffer_size - msg_size);
        conn->recv_buffer_size -= msg_size;

        if (dispatch_ret < 0) return -1;
    }

    return 1;
}

/* The relay only sees a role and room number. The TLS handshake runs
 * between the two desktop apps once the relay acknowledges the pairing. */
static rd_socket_t relay_try(const rd_transport_config *cfg,char role,rd_socket_t sock) {
    if(sock==RD_SOCKET_INVALID && socket_connect(cfg->bind_address,cfg->port,&sock))return RD_SOCKET_INVALID;
    int one=1;
    setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,(char *)&one,sizeof(one));
    int registering=role=='H' && cfg->register_id;
    char hello[12]={'R','D','2',registering?'I':role};
    memcpy(hello+4,cfg->relay_room,8);
    rd_connection raw={.socket=sock};
    if (connection_send_all(&raw,hello,sizeof(hello))) {
        socket_close(sock);
        return RD_SOCKET_INVALID;
    }
    if(registering || role=='C') {
        char status=0;
        if(socket_wait_ready(sock,0,5000)<=0 || recv(sock,&status,1,0)!=1 || status!=(registering?'=':'+')) {
            socket_close(sock);
            return RD_SOCKET_INVALID;
        }
    }
    return sock;
}

/* Race only the TCP handshakes. Sending an ID to both ports would consume
 * two registrations or create two simultaneous requests for one session. */
static int first_relay(const rd_transport_config routes[2],rd_socket_t *winner) {
    SOCKET sockets[2]={INVALID_SOCKET,INVALID_SOCKET};
    struct addrinfo hints={0},*addresses[2]={0};
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_protocol=IPPROTO_TCP;
    for(int i=0;i<2;++i) {
        char port[6];
        snprintf(port,sizeof(port),"%u",routes[i].port);
        if(getaddrinfo(routes[i].bind_address,port,&hints,addresses+i))addresses[i]=NULL;
    }
    int best=-1;
    for(int i=0;i<2;++i) {
        struct addrinfo *a=addresses[i];
        if(!a)continue;
        SOCKET s=socket(a->ai_family,a->ai_socktype,a->ai_protocol);
        if(s==INVALID_SOCKET)continue;
        if(socket_set_nonblocking(s)) {socket_close(s);continue;}
        sockets[i]=s;
        if(!connect(s,a->ai_addr,(int)a->ai_addrlen)){best=i;break;}
        int err=WSAGetLastError();
        if(err!=WSAEWOULDBLOCK && err!=WSAEINPROGRESS) {
            socket_close(s);sockets[i]=INVALID_SOCKET;
        }
    }
    ULONGLONG until=GetTickCount64()+2200;
    while(best<0) {
        fd_set writes,errors;
        FD_ZERO(&writes);
        for(int i=0;i<2;i++)if(sockets[i]!=INVALID_SOCKET)FD_SET(sockets[i],&writes);
        ULONGLONG now=GetTickCount64();
        if(!writes.fd_count || now>=until)break;
        errors=writes;
        long left=(long)(until-now);
        struct timeval tv={left/1000,(left%1000)*1000};
        if(select(0,NULL,&writes,&errors,&tv)<=0)break;
        for(int i=0;i<2;i++) {
            SOCKET s=sockets[i];
            if(s==INVALID_SOCKET || (!FD_ISSET(s,&writes)&&!FD_ISSET(s,&errors)))continue;
            int err=0,len=sizeof(err);
            if(!FD_ISSET(s,&errors) && !getsockopt(s,SOL_SOCKET,SO_ERROR,(char*)&err,&len) && !err) {
                best=i;break;
            }
            socket_close(s);sockets[i]=INVALID_SOCKET;
        }
    }
    for(int i=0;i<2;i++) {
        if(addresses[i])freeaddrinfo(addresses[i]);
        if(best==i)*winner=sockets[i];
        else if(sockets[i]!=INVALID_SOCKET)socket_close(sockets[i]);
    }
    return best;
}

static rd_socket_t relay_connect(const rd_transport_config *cfg,char role) {
    if(!cfg->pairing_key || !cfg->bind_address || strlen(cfg->relay_room)!=8)return RD_SOCKET_INVALID;
    if(!cfg->alternate_relay)return relay_try(cfg,role,RD_SOCKET_INVALID);
    rd_transport_config routes[2]={*cfg,*cfg};
    routes[1].bind_address=cfg->alternate_relay;
    routes[1].port=cfg->alternate_port;
    rd_socket_t s=RD_SOCKET_INVALID;
    int chosen=first_relay(routes,&s);
    if(chosen<0)chosen=0;
    s=relay_try(&routes[chosen],role,s);
    if(s!=RD_SOCKET_INVALID)return s;
    return relay_try(&routes[1-chosen],role,RD_SOCKET_INVALID);
}

/* Server implementation */
rd_server *rd_server_create(const rd_transport_config *config) {
    if (!config) return NULL;

    rd_server *server = calloc(1, sizeof(rd_server));
    if (!server) return NULL;

    server->config = *config;
    /* The select()-based loop uses fd_set, which can hold at most FD_SETSIZE sockets;
     * reserve one slot for the listening socket. */
    server->max_connections = config->single_peer ? 1 : FD_SETSIZE - 1;
    server->connections = calloc(server->max_connections, sizeof(*server->connections));
    if (!server->connections) {
        free(server);
        return NULL;
    }

    rd_socket_t listen_sock = config->relay_room ? relay_connect(config,'H') :
        socket_create_server(config->bind_address, config->port);
    if (listen_sock == RD_SOCKET_INVALID) {
        free(server->connections);
        free(server);
        return NULL;
    }
    server->listen_socket = (rd_socket_t)listen_sock;
    server->relay_seen_ms=GetTickCount64();
    socket_set_nonblocking(server->listen_socket);

    return server;
}

void rd_server_destroy(rd_server *server) {
    if (!server) return;
    rd_server_stop(server);
    socket_close(server->listen_socket);
    for (size_t i = 0; i < server->connection_count; i++) {
        connection_destroy(server->connections[i]);
    }
    free(server->connections);
    free(server);
}

void rd_server_stop(rd_server *server) {
    if (server) server->running = 0;
}

static int server_step(rd_server *server,long wait_us) {
    fd_set read_fds, write_fds;
    FD_ZERO(&read_fds);
    FD_ZERO(&write_fds);

    rd_socket_t max_fd = 0;
    if (server->listen_socket!=RD_SOCKET_INVALID) {
        FD_SET(server->listen_socket, &read_fds);
        max_fd = server->listen_socket;
    } else if (!server->connection_count) return -1;

    /* Add client sockets */
    for (size_t i = 0; i < server->connection_count; i++) {
        rd_connection *conn = server->connections[i];
        if (conn->socket != RD_SOCKET_INVALID) {
            FD_SET(conn->socket, &read_fds);
            if (conn->head) FD_SET(conn->socket, &write_fds);
            if (conn->socket > max_fd) max_fd = conn->socket;
        }
    }

    struct timeval tv = {0, wait_us};
    int activity = select((int)max_fd + 1, &read_fds, &write_fds, NULL, &tv);
    if (activity < 0) {
#ifdef _WIN32
        if (WSAGetLastError() == WSAEINTR) return 0;
#else
        if (errno == EINTR) return 0;
#endif
        return -1;
    }

    /* Accept new connections */
    /* A lost Wi-Fi or NAT mapping may not generate a TCP close. Waiting
       registrations receive '*' every 25s. Retry after two missed pulses. */
    if(server->config.register_id && server->listen_socket!=RD_SOCKET_INVALID &&
       !FD_ISSET(server->listen_socket,&read_fds) &&
       GetTickCount64()-server->relay_seen_ms>65000)return -1;
    if (server->listen_socket!=RD_SOCKET_INVALID && FD_ISSET(server->listen_socket, &read_fds)) {
        rd_socket_t client_sock;
        for (int n=0;n<8;++n) {
            if (server->config.relay_room) {
                if (n) break;
                char ack;
                if(recv(server->listen_socket,&ack,1,0)!=1)return -1;
                if(ack=='*' && server->config.register_id) {
                    server->relay_seen_ms=GetTickCount64();
                    break;
                }
                if(ack!='+')return -1;
                client_sock=server->listen_socket;
                server->listen_socket=RD_SOCKET_INVALID;
            } else if (socket_accept(server->listen_socket,&client_sock)) break;
            if (server->connection_count >= server->max_connections) {
                socket_close(client_sock);
                continue;
            }
            socket_set_nonblocking(client_sock);

            rd_tls_ctx *tls = NULL;
            int tls_ok = 1;
            if (server->config.use_tls) {
                tls = calloc(1, sizeof(rd_tls_ctx));
                if (!tls) {
                    tls_ok = 0;
                } else if (tls_init_server(tls, &server->config) != 0) {
                    tls_free(tls);
                    free(tls);
                    tls = NULL;
                    tls_ok = 0;
                }
            }

            if (!tls_ok) {
                socket_close(client_sock);
                continue;
            }

            rd_connection *conn = connection_create(client_sock, tls);
            if (!conn) {
                socket_close(client_sock);
                if (tls) {
                    tls_free(tls);
                    free(tls);
                }
                continue;
            }

            conn->user_data = server->config.user_data;
            conn->on_message = server->config.on_message;
            conn->callback_user_data = server->config.user_data;

            if (server->connection_count >= server->max_connections) {
                connection_destroy(conn);
                continue;
            }

            size_t idx = server->connection_count++;
            server->connections[idx] = conn;
            rd_connection *stored = conn;

            if (!tls) {
                /* Plaintext connections are immediately usable */
                rd_connection_send(stored, RD_MSG_HELLO, NULL, 0);
                if (server->config.on_connect) {
                    server->config.on_connect(stored, server->config.user_data);
                }
            }
        }
    }

    /* Process existing connections */
    for (size_t i = 0; i < server->connection_count; ) {
        rd_connection *conn = server->connections[i];
        if (conn->socket == RD_SOCKET_INVALID) {
            i++;
            continue;
        }

        int disconnected = conn->state == RD_CONN_DISCONNECTED || conn->state == RD_CONN_ERROR;
        if (!disconnected && conn->head && FD_ISSET(conn->socket,&write_fds) &&
            flush_output(conn)<0) disconnected=1;

        /* Handle handshake */
        if (conn->state == RD_CONN_HANDSHAKE) {
            int ret = GetTickCount64() - conn->accepted_ms >= 8000 ? -1 : connection_do_handshake(conn);
            if (ret < 0) {
                disconnected = 1;
            } else if (ret == 0) {
                /* Handshake complete: send HELLO and announce connection */
                conn->state = RD_CONN_CONNECTED;
                rd_connection_send(conn, RD_MSG_HELLO, NULL, 0);
                if (server->config.on_connect) {
                    server->config.on_connect(conn, server->config.user_data);
                }
            }
        }

        /* Process messages */
        if (!disconnected && conn->state == RD_CONN_CONNECTED &&
            (FD_ISSET(conn->socket, &read_fds) || (conn->tls && tls_pending(conn->tls)))) {
            /* A file block spans multiple TLS records. Drain ready data
             * without making the UI wait one timer interval per record. */
            ULONGLONG start=GetTickCount64();
            for(int j=0;j<64;j++) {
                int ret=connection_process_messages(conn);
                if(ret<0)disconnected=1;
                if(ret<=0 || GetTickCount64()-start>=8)break;
            }
        }

        if (disconnected) {
            if (server->config.on_disconnect) {
                server->config.on_disconnect(conn, server->config.user_data);
            }
            connection_destroy(conn);
            /* Remove from array */
            if (i < server->connection_count - 1) {
                server->connections[i] = server->connections[server->connection_count - 1];
            }
            server->connection_count--;
        } else {
            i++;
        }
    }

    /* Periodic housekeeping / streaming work, on the transport thread. */
    if (server->running && server->config.on_tick) {
        server->config.on_tick(server->config.user_data);
    }
    return 0;
}

int rd_server_run(rd_server *server) {
    if (!server) return -1;
    server->running=1;
    while(server->running) if(server_step(server,10000))return -1;
    return 0;
}

/* Modeless sharing panels use the UI timer instead of a nested message loop. */
int rd_transport_poll_server(rd_transport *t) {
    if(!t||!t->server)return -1;
    return server_step(t->server,0);
}

uint16_t rd_transport_listening_port(rd_transport *t) {
    struct sockaddr_in local={0};
    int len=sizeof(local);
    if(!t || !t->server || t->server->config.relay_room ||
        getsockname(t->server->listen_socket,(struct sockaddr*)&local,&len))return 0;
    return ntohs(local.sin_port);
}

/* Client connection */
rd_connection *rd_client_connect(const char *host, uint16_t port, const rd_transport_config *config) {
    if (!host || !config) return NULL;

    rd_socket_t sock;
    if (config->relay_room) {
        sock=relay_connect(config,'C');
        /* Registration can finish slightly after the switch acknowledgement.
           Never repeat a TLS handshake, even if the password is rejected. */
        for(int i=1;config->retry_lookup&&sock==RD_SOCKET_INVALID&&i<=2;i++){
#ifdef _WIN32
            Sleep(300*i);
#else
            usleep(300000*i);
#endif
            sock=relay_connect(config,'C');
        }
        if (sock==RD_SOCKET_INVALID) return NULL;
    } else if (socket_connect(host, port, &sock) < 0) {
        return NULL;
    }

    socket_set_nonblocking(sock);

    rd_tls_ctx *tls = NULL;
    if (config->use_tls) {
        tls = calloc(1, sizeof(rd_tls_ctx));
        if (!tls || tls_init_client(tls, config) != 0) {
            socket_close(sock);
            if (tls) {
                tls_free(tls);
                free(tls);
            }
            return NULL;
        }
    }

    rd_connection *conn = connection_create(sock, tls);
    if (!conn) {
        socket_close(sock);
        if (tls) {
            tls_free(tls);
            free(tls);
        }
        return NULL;
    }

    conn->user_data = config->user_data;
    conn->on_message = config->on_message;
    conn->callback_user_data = config->user_data;

    if (tls) {
        /* Start handshake */
        int ret = connection_do_handshake(conn);
        if (ret < 0) {
            rd_connection_free(conn);
            return NULL;
        }

        /* Wait for handshake to complete (with timeout) */
        int attempts = 50; /* 5 seconds max */
        while (attempts-- > 0 && conn->state == RD_CONN_HANDSHAKE) {
            ret = connection_do_handshake(conn);
            if (ret < 0) {
                rd_connection_free(conn);
                return NULL;
            }
            if (ret == 0) break;
#ifdef _WIN32
            Sleep(100);
#else
            usleep(100000);
#endif
        }

        if (conn->state != RD_CONN_CONNECTED) {
            rd_connection_free(conn);
            return NULL;
        }
    } else {
        conn->state = RD_CONN_CONNECTED;
    }

    if (config->on_connect) {
        config->on_connect(conn, config->user_data);
    }

    return conn;
}

/* Keep packet storage stable across TLS retries. Always return to the event
 * loop on backpressure so an upload cannot deadlock a simultaneous frame. */
static int flush_output(rd_connection *conn) {
    for (int i=0;conn->head && i<32;++i) {
        rd_packet *p=conn->head;
        const uint8_t *buf=p->bytes+p->offset;
        size_t n=p->size-p->offset;
        int rc;
        if (conn->tls) {
            rc=mbedtls_ssl_write(&conn->tls->ssl,buf,n);
            if (rc==MBEDTLS_ERR_SSL_WANT_WRITE || rc==MBEDTLS_ERR_SSL_WANT_READ) return 0;
        } else {
            rc=send(conn->socket,(const char*)buf,(int)n,0);
            if (rc<0 && WSAGetLastError()==WSAEWOULDBLOCK) return 0;
        }
        if (rc<=0) { conn->state=RD_CONN_ERROR; return -1; }
        p->offset+=rc;
        if (p->offset==p->size) {
            conn->head=p->next;
            if (!conn->head) conn->tail=NULL;
            conn->queued-=p->size+sizeof(*p);
            free(p);
        }
    }
    return 0;
}

int rd_connection_send(rd_connection *conn, rd_message_type type, const void *payload, uint32_t size) {
    if (!conn || conn->state != RD_CONN_CONNECTED) return -1;
    if (size > RD_MAX_PAYLOAD || (size > 0 && !payload)) return -1;
    if (conn->tls && !conn->tls->handshake_done) return -1;

    rd_message_header header = {htonl(size), htons((uint16_t)type), htons(RD_PROTOCOL_VERSION)};

    size_t bytes=sizeof(rd_packet)+sizeof(header)+size;
    rd_packet *packet=conn->queued+bytes<=2*RD_MAX_PAYLOAD ? malloc(bytes) : NULL;
    if (!packet) {
        conn->state = RD_CONN_ERROR;
        return -1;
    }
    packet->next=NULL;
    packet->size=sizeof(header)+size;
    packet->offset=0;
    memcpy(packet->bytes,&header,sizeof(header));
    if (size) memcpy(packet->bytes+sizeof(header),payload,size);
    conn->queued+=bytes;
    if (conn->tail) conn->tail->next=packet;
    else conn->head=packet;
    conn->tail=packet;
    return flush_output(conn);
}

int rd_connection_poll(rd_connection *conn, int timeout_ms) {
    if (!conn) return -1;

    if (conn->state == RD_CONN_HANDSHAKE) {
        int ready = socket_wait_ready(conn->socket, 0, timeout_ms);
        if (ready < 0) return -1;
        if (ready == 0) return 0;

        int hs_ret = connection_do_handshake(conn);
        if (hs_ret < 0) return -1;
        if (hs_ret == 0) {
            conn->state = RD_CONN_CONNECTED;
        }
        return 1;
    }

    if (conn->state != RD_CONN_CONNECTED) return -1;
    if (conn->head && flush_output(conn)) return -1;

    /* TLS may already hold decrypted application bytes from a previous read. */
    if (conn->tls && tls_pending(conn->tls) > 0) {
        return connection_process_messages(conn);
    }

    int ready = socket_wait_ready(conn->socket, 0, timeout_ms);
    if (ready < 0) return -1;
    if (ready == 0) return 0;
    return connection_process_messages(conn);
}

void rd_connection_close(rd_connection *conn) {
    if (!conn) return;
    if (!conn->head && conn->tls && conn->tls->handshake_done) {
        mbedtls_ssl_close_notify(&conn->tls->ssl);
    }
    conn->state = RD_CONN_DISCONNECTED;
}

void rd_connection_free(rd_connection *conn) {
    if (!conn) return;
    rd_connection_close(conn);
    connection_destroy(conn);
}

void rd_connection_set_user_data(rd_connection *conn, void *data) {
    if (conn) conn->user_data = data;
}

void *rd_connection_get_user_data(const rd_connection *conn) {
    return conn ? conn->user_data : NULL;
}

rd_connection_state rd_connection_get_state(const rd_connection *conn) {
    return conn ? conn->state : RD_CONN_DISCONNECTED;
}

/* ============================================================================
 * High-level transport API (see rd_transport.h)
 * ========================================================================== */

static void transport_tick(void *user_data) {
    rd_transport *t = user_data;
    t->config.on_tick(t->config.user_data);
}

static void transport_call_on_connect(rd_connection *conn, void *user_data) {
    rd_transport *t = (rd_transport *)user_data;
    if (t && t->config.on_connect) t->config.on_connect(conn, t->config.user_data);
}

static void transport_call_on_disconnect(rd_connection *conn, void *user_data) {
    rd_transport *t = (rd_transport *)user_data;
    if (t && t->router) rd_router_remove_connection(t->router, conn);
    if (t && t->config.on_disconnect) t->config.on_disconnect(conn, t->config.user_data);
}

static void transport_call_on_error(rd_connection *conn, int error_code, void *user_data) {
    rd_transport *t = (rd_transport *)user_data;
    if (t && t->config.on_error) t->config.on_error(conn, error_code, t->config.user_data);
}

static int transport_call_on_message(rd_connection *conn, const rd_message_header *header,
                                     const void *payload, void *user_data) {
    rd_transport *t = (rd_transport *)user_data;
    if (!t) return -1;
    if (t->router) {
        return rd_router_process_message(t->router, conn, header, payload);
    }
    if (t->config.on_message) {
        return t->config.on_message(conn, header, payload, t->config.user_data);
    }
    return 0;
}

void rd_transport_config_default(rd_transport_config *config) {
    if (!config) return;
    memset(config, 0, sizeof(*config));
    config->port = 21117;
    config->use_tls = 1;
    config->verify_peer = 0;
    config->is_server = 0;
}

rd_transport *rd_transport_create(const rd_transport_config *config) {
    if (!config || (config->pairing_key && !config->use_tls)) return NULL;
    if (rd_transport_init() != 0) return NULL;

    rd_transport *t = calloc(1, sizeof(*t));
    if (!t) return NULL;

    t->config = *config;
    t->is_server = config->is_server;

    if (config->is_server) {
        rd_transport_config sc = *config;
        sc.on_connect = transport_call_on_connect;
        sc.on_disconnect = transport_call_on_disconnect;
        sc.on_message = transport_call_on_message;
        sc.on_error = transport_call_on_error;
        if (sc.on_tick) sc.on_tick = transport_tick;
        sc.user_data = t;
        t->server = rd_server_create(&sc);
        if (!t->server) {
            free(t);
            return NULL;
        }
    }

    return t;
}

void rd_transport_destroy(rd_transport *transport) {
    if (!transport) return;
    if (transport->connection) {
        rd_connection_free(transport->connection);
        transport->connection = NULL;
    }
    if (transport->server) {
        rd_server_destroy(transport->server);
        transport->server = NULL;
    }
    free(transport);
}

int rd_transport_start(rd_transport *transport, rd_router *router) {
    if (!transport) return -1;
    transport->router = router;

    if (transport->is_server) {
        if (!transport->server) return -1;
        return rd_server_run(transport->server);
    }

    rd_transport_config cc = transport->config;
    cc.on_connect = transport_call_on_connect;
    cc.on_disconnect = transport_call_on_disconnect;
    cc.on_message = transport_call_on_message;
    cc.on_error = transport_call_on_error;
    cc.user_data = transport;

    const char *host = transport->config.bind_address ? transport->config.bind_address : "127.0.0.1";
    transport->connection = rd_client_connect(host, transport->config.port, &cc);
    return transport->connection ? 0 : -1;
}

void rd_transport_stop(rd_transport *transport) {
    if (!transport) return;
    if (transport->server) rd_server_stop(transport->server);
    if (transport->connection) rd_connection_close(transport->connection);
}

rd_connection *rd_transport_get_connection(rd_transport *transport) {
    return transport ? transport->connection : NULL;
}

const char *rd_transport_get_peer_addr(rd_connection *conn) {
    if (!conn) return "";
    return conn->peer_addr;
}

/* Generate self-signed certificate */
int rd_generate_self_signed_cert(const char *cert_path, const char *key_path, const char *common_name) {
    int ret;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_x509write_cert crt;
    mbedtls_pk_context key;

    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr_drbg);
    mbedtls_x509write_crt_init(&crt);
    mbedtls_pk_init(&key);

    const char *pers = "rd_cert_gen";

    if ((ret = mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                     (const unsigned char *)pers, strlen(pers))) != 0) {
        goto cleanup;
    }

    if ((ret = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA))) != 0) goto cleanup;
    if ((ret = mbedtls_rsa_gen_key(mbedtls_pk_rsa(key), mbedtls_ctr_drbg_random, &ctr_drbg, 2048, 65537)) != 0) goto cleanup;

    mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&crt, &key);
    mbedtls_x509write_crt_set_issuer_key(&crt, &key);

    char subject[256];
    snprintf(subject, sizeof(subject), "CN=%s", common_name ? common_name : "RemoteDesktop");
    if ((ret = mbedtls_x509write_crt_set_subject_name(&crt, subject)) != 0) goto cleanup;
    if ((ret = mbedtls_x509write_crt_set_issuer_name(&crt, subject)) != 0) goto cleanup;

    mbedtls_x509write_crt_set_basic_constraints(&crt, 1, -1);
    mbedtls_x509write_crt_set_key_usage(&crt, MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_ENCIPHERMENT);

    unsigned char serial_raw[16];
    if ((ret = mbedtls_ctr_drbg_random(&ctr_drbg, serial_raw, sizeof(serial_raw))) != 0) goto cleanup;
    serial_raw[0] &= 0x7F;  /* keep the serial positive */
    if (serial_raw[0] == 0) serial_raw[0] = 1;
    if ((ret = mbedtls_x509write_crt_set_serial_raw(&crt, serial_raw, sizeof(serial_raw))) != 0) goto cleanup;

    time_t now = time(NULL);
    struct tm *tm = gmtime(&now);
    char not_before[20], not_after[20];
    strftime(not_before, sizeof(not_before), "%Y%m%d%H%M%S", tm);
    tm->tm_year += 1; /* 1 year validity */
    strftime(not_after, sizeof(not_after), "%Y%m%d%H%M%S", tm);

    if ((ret = mbedtls_x509write_crt_set_validity(&crt, not_before, not_after)) != 0) goto cleanup;

    /* Write certificate */
    unsigned char cert_buf[4096];
    if ((ret = mbedtls_x509write_crt_pem(&crt, cert_buf, sizeof(cert_buf),
                                         mbedtls_ctr_drbg_random, &ctr_drbg)) != 0) goto cleanup;

    FILE *f = fopen(cert_path, "wb");
    if (!f) { ret = -1; goto cleanup; }
    fwrite(cert_buf, 1, strlen((char *)cert_buf), f);
    fclose(f);

    /* Write private key */
    unsigned char key_buf[4096];
    if ((ret = mbedtls_pk_write_key_pem(&key, key_buf, sizeof(key_buf))) != 0) goto cleanup;

    f = fopen(key_path, "wb");
    if (!f) { ret = -1; goto cleanup; }
    fwrite(key_buf, 1, strlen((char *)key_buf), f);
    fclose(f);

    ret = 0;

cleanup:
    mbedtls_pk_free(&key);
    mbedtls_x509write_crt_free(&crt);
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);
    return ret;
}
