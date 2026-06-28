/*
 * Distributed Chat Server
 * TCP + TLS (OpenSSL) + SQLite persistence + rooms + private messaging
 *
 * Build: make
 * Run  : ./chatserver
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include "protocol.h"
#include "db.h"

#define MAX_CLIENTS 128
#define CERT_FILE   "server.crt"
#define KEY_FILE    "server.key"
#define DB_FILE     "chat.db"
#define BACKLOG     16

/* ── Client record ─────────────────────────────────────────────────── */
typedef struct {
    int    fd;
    SSL   *ssl;
    char   nick[MAX_NICK_LEN];
    char   room[MAX_ROOM_LEN];
    int    active;               /* 1 while the thread is running */
    struct sockaddr_in addr;
} Client;

static Client           clients[MAX_CLIENTS];
static pthread_mutex_t  clients_mtx = PTHREAD_MUTEX_INITIALIZER;
static SSL_CTX         *g_ctx;
static volatile int     g_running = 1;

/* ── I/O helpers ────────────────────────────────────────────────────── */
static int ssl_read_exact(SSL *ssl, void *buf, int len) {
    int done = 0;
    while (done < len) {
        int r = SSL_read(ssl, (char *)buf + done, len - done);
        if (r <= 0) return -1;
        done += r;
    }
    return done;
}

static int ssl_write_exact(SSL *ssl, const void *buf, int len) {
    int done = 0;
    while (done < len) {
        int r = SSL_write(ssl, (const char *)buf + done, len - done);
        if (r <= 0) return -1;
        done += r;
    }
    return done;
}

/* Send a length-prefixed message to a single SSL connection. */
static int send_msg(SSL *ssl, const char *msg) {
    uint32_t len  = (uint32_t)strlen(msg);
    uint32_t nlen = htonl(len);
    if (ssl_write_exact(ssl, &nlen, 4) < 0) return -1;
    if (ssl_write_exact(ssl, msg,  (int)len) < 0) return -1;
    return 0;
}

/* Receive a length-prefixed message; returns bytes read or -1 on error. */
static int recv_msg(SSL *ssl, char *buf, int bufsz) {
    uint32_t nlen;
    if (ssl_read_exact(ssl, &nlen, 4) < 0) return -1;
    uint32_t len = ntohl(nlen);
    if (len == 0 || len >= (uint32_t)(bufsz - 1)) return -1;
    if (ssl_read_exact(ssl, buf, (int)len) < 0) return -1;
    buf[len] = '\0';
    return (int)len;
}

/* ── Broadcast helpers ──────────────────────────────────────────────── */

/* Broadcast to everyone in the same room (or all if room == NULL). */
static void broadcast_room(const char *room, const char *msg, SSL *exclude) {
    pthread_mutex_lock(&clients_mtx);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) continue;
        if (clients[i].ssl == exclude) continue;
        if (room && strcmp(clients[i].room, room) != 0) continue;
        send_msg(clients[i].ssl, msg);
    }
    pthread_mutex_unlock(&clients_mtx);
}

/* Send to a specific nickname; returns 0 if found, -1 if not. */
static int send_to_nick(const char *nick, const char *msg) {
    pthread_mutex_lock(&clients_mtx);
    int found = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && strcmp(clients[i].nick, nick) == 0) {
            send_msg(clients[i].ssl, msg);
            found = 0;
            break;
        }
    }
    pthread_mutex_unlock(&clients_mtx);
    return found;
}

/* ── Nick / room utilities ──────────────────────────────────────────── */
static int nick_taken(const char *nick) {
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].active && strcmp(clients[i].nick, nick) == 0)
            return 1;
    return 0;
}

static int valid_nick(const char *nick) {
    if (!nick || !*nick || strlen(nick) >= MAX_NICK_LEN) return 0;
    for (const char *p = nick; *p; p++)
        if (*p == ' ' || *p == '|' || *p == '\n' || *p == '\r') return 0;
    return 1;
}

static int valid_room(const char *room) {
    if (!room || !*room || strlen(room) >= MAX_ROOM_LEN) return 0;
    for (const char *p = room; *p; p++)
        if (*p == ' ' || *p == '|' || *p == '\n' || *p == '\r') return 0;
    return 1;
}

/* ── History callback ───────────────────────────────────────────────── */
typedef struct { SSL *ssl; } HistCtx;

static void history_send(const char *nick, time_t ts,
                         const char *room, const char *text, void *arg) {
    HistCtx *ctx = (HistCtx *)arg;
    char msg[MAX_MSG_LEN + 256];
    snprintf(msg, sizeof msg, "HISTORY %s|%ld|%s|%s", nick, (long)ts, room, text);
    send_msg(ctx->ssl, msg);
}

/* ── Client thread ──────────────────────────────────────────────────── */
static void client_cleanup(Client *c) {
    char sys[MAX_NICK_LEN + 64];

    pthread_mutex_lock(&clients_mtx);
    int was_active = c->active;
    c->active = 0;
    char nick[MAX_NICK_LEN];
    char room[MAX_ROOM_LEN];
    strncpy(nick, c->nick, sizeof nick);
    strncpy(room, c->room, sizeof room);
    pthread_mutex_unlock(&clients_mtx);

    if (was_active && nick[0]) {
        snprintf(sys, sizeof sys, "SYSTEM %s has left the chat", nick);
        broadcast_room(room, sys, NULL);
        printf("[server] %s disconnected from room %s\n", nick, room);
    }

    SSL_shutdown(c->ssl);
    SSL_free(c->ssl);
    close(c->fd);

    pthread_mutex_lock(&clients_mtx);
    c->ssl  = NULL;
    c->fd   = -1;
    c->nick[0] = '\0';
    c->room[0] = '\0';
    pthread_mutex_unlock(&clients_mtx);
}

static void *client_thread(void *arg) {
    Client *c = (Client *)arg;
    char buf[MAX_MSG_LEN + 8];
    char out[MAX_MSG_LEN + 256];

    /* Step 1: require NICK before anything else */
    while (1) {
        if (recv_msg(c->ssl, buf, sizeof buf) < 0) goto done;

        if (strncmp(buf, "NICK ", 5) == 0) {
            char nick[MAX_NICK_LEN];
            snprintf(nick, sizeof nick, "%s", buf + 5);
            /* Trim trailing newline/space */
            for (char *p = nick + strlen(nick) - 1;
                 p >= nick && (*p == '\n' || *p == '\r' || *p == ' '); p--)
                *p = '\0';

            if (!valid_nick(nick)) {
                send_msg(c->ssl, "ERROR Invalid nickname");
                continue;
            }

            pthread_mutex_lock(&clients_mtx);
            int taken = nick_taken(nick);
            if (!taken) {
                strncpy(c->nick, nick, MAX_NICK_LEN - 1);
                strncpy(c->room, DEFAULT_ROOM, MAX_ROOM_LEN - 1);
            }
            pthread_mutex_unlock(&clients_mtx);

            if (taken) {
                send_msg(c->ssl, "ERROR Nickname already in use");
                continue;
            }

            snprintf(out, sizeof out, "OK Welcome %s, you are in room #%s",
                     nick, DEFAULT_ROOM);
            send_msg(c->ssl, out);

            snprintf(out, sizeof out, "SYSTEM %s joined #%s", nick, DEFAULT_ROOM);
            broadcast_room(DEFAULT_ROOM, out, c->ssl);
            printf("[server] %s connected from %s\n",
                   nick, inet_ntoa(c->addr.sin_addr));
            break;
        } else {
            send_msg(c->ssl, "ERROR You must set a nickname first (NICK <name>)");
        }
    }

    /* Step 2: main command loop */
    while (g_running) {
        int r = recv_msg(c->ssl, buf, sizeof buf);
        if (r < 0) break;

        /* Trim trailing whitespace */
        for (int i = r - 1; i >= 0 && (buf[i] == '\n' || buf[i] == '\r'); i--)
            buf[i] = '\0';

        /* ── MSG ───────────────────────────────────── */
        if (strncmp(buf, "MSG ", 4) == 0) {
            const char *text = buf + 4;
            pthread_mutex_lock(&clients_mtx);
            char room[MAX_ROOM_LEN], nick[MAX_NICK_LEN];
            strncpy(room, c->room, sizeof room);
            strncpy(nick, c->nick, sizeof nick);
            pthread_mutex_unlock(&clients_mtx);

            snprintf(out, sizeof out, "BROADCAST %s|%s|%s", nick, room, text);
            broadcast_room(room, out, NULL);
            db_save_message(nick, room, text, 0, NULL);
        }

        /* ── PRIVMSG ────────────────────────────────── */
        else if (strncmp(buf, "PRIVMSG ", 8) == 0) {
            char *rest = buf + 8;
            char *sp   = strchr(rest, ' ');
            if (!sp) { send_msg(c->ssl, "ERROR Usage: PRIVMSG <nick> <text>"); continue; }
            *sp = '\0';
            const char *target = rest;
            const char *text   = sp + 1;

            pthread_mutex_lock(&clients_mtx);
            char nick[MAX_NICK_LEN];
            strncpy(nick, c->nick, sizeof nick);
            pthread_mutex_unlock(&clients_mtx);

            if (strcmp(target, nick) == 0) {
                send_msg(c->ssl, "ERROR Cannot message yourself");
                continue;
            }

            snprintf(out, sizeof out, "PRIVATE %s|%s", nick, text);
            if (send_to_nick(target, out) < 0) {
                send_msg(c->ssl, "ERROR User not found");
            } else {
                /* Echo confirmation to sender */
                snprintf(out, sizeof out, "PRIVATE_SENT %s|%s", target, text);
                send_msg(c->ssl, out);
                db_save_message(nick, "private", text, 1, target);
            }
        }

        /* ── JOIN ────────────────────────────────────── */
        else if (strncmp(buf, "JOIN ", 5) == 0) {
            char newroom[MAX_ROOM_LEN];
            snprintf(newroom, sizeof newroom, "%s", buf + 5);
            for (char *p = newroom + strlen(newroom) - 1;
                 p >= newroom && (*p == ' ' || *p == '\n' || *p == '\r'); p--)
                *p = '\0';

            if (!valid_room(newroom)) {
                send_msg(c->ssl, "ERROR Invalid room name");
                continue;
            }

            pthread_mutex_lock(&clients_mtx);
            char oldroom[MAX_ROOM_LEN], nick[MAX_NICK_LEN];
            strncpy(oldroom, c->room, sizeof oldroom);
            strncpy(nick,    c->nick, sizeof nick);
            strncpy(c->room, newroom, MAX_ROOM_LEN - 1);
            pthread_mutex_unlock(&clients_mtx);

            snprintf(out, sizeof out, "SYSTEM %s left #%s", nick, oldroom);
            broadcast_room(oldroom, out, c->ssl);

            snprintf(out, sizeof out, "OK Joined #%s", newroom);
            send_msg(c->ssl, out);

            snprintf(out, sizeof out, "SYSTEM %s joined #%s", nick, newroom);
            broadcast_room(newroom, out, c->ssl);
        }

        /* ── LEAVE ───────────────────────────────────── */
        else if (strcmp(buf, "LEAVE") == 0) {
            pthread_mutex_lock(&clients_mtx);
            char oldroom[MAX_ROOM_LEN], nick[MAX_NICK_LEN];
            strncpy(oldroom, c->room, sizeof oldroom);
            strncpy(nick,    c->nick, sizeof nick);
            strncpy(c->room, DEFAULT_ROOM, MAX_ROOM_LEN - 1);
            pthread_mutex_unlock(&clients_mtx);

            if (strcmp(oldroom, DEFAULT_ROOM) == 0) {
                send_msg(c->ssl, "ERROR Already in #general");
                continue;
            }

            snprintf(out, sizeof out, "SYSTEM %s left #%s", nick, oldroom);
            broadcast_room(oldroom, out, c->ssl);

            snprintf(out, sizeof out, "OK Returned to #%s", DEFAULT_ROOM);
            send_msg(c->ssl, out);

            snprintf(out, sizeof out, "SYSTEM %s joined #%s", nick, DEFAULT_ROOM);
            broadcast_room(DEFAULT_ROOM, out, c->ssl);
        }

        /* ── HISTORY ────────────────────────────────── */
        else if (strncmp(buf, "HISTORY ", 8) == 0) {
            int n = atoi(buf + 8);
            if (n <= 0 || n > 200) n = 50;

            pthread_mutex_lock(&clients_mtx);
            char room[MAX_ROOM_LEN];
            strncpy(room, c->room, sizeof room);
            pthread_mutex_unlock(&clients_mtx);

            HistCtx ctx = { c->ssl };
            int cnt = db_get_history(room, n, history_send, &ctx);
            snprintf(out, sizeof out, "OK History sent (%d messages)", cnt);
            send_msg(c->ssl, out);
        }

        /* ── USERS ──────────────────────────────────── */
        else if (strcmp(buf, "USERS") == 0) {
            char list[4096] = "USERLIST ";
            int  first = 1;

            pthread_mutex_lock(&clients_mtx);
            char room[MAX_ROOM_LEN];
            strncpy(room, c->room, sizeof room);
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (!clients[i].active) continue;
                if (strcmp(clients[i].room, room) != 0) continue;
                if (!first) strncat(list, ",", sizeof list - strlen(list) - 1);
                strncat(list, clients[i].nick, sizeof list - strlen(list) - 1);
                first = 0;
            }
            pthread_mutex_unlock(&clients_mtx);

            send_msg(c->ssl, list);
        }

        /* ── ROOMS ──────────────────────────────────── */
        else if (strcmp(buf, "ROOMS") == 0) {
            char seen[MAX_CLIENTS][MAX_ROOM_LEN];
            int  nseen = 0;
            char list[4096] = "ROOMLIST ";
            int  first = 1;

            pthread_mutex_lock(&clients_mtx);
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (!clients[i].active) continue;
                int dup = 0;
                for (int j = 0; j < nseen; j++)
                    if (strcmp(seen[j], clients[i].room) == 0) { dup = 1; break; }
                if (dup) continue;
                strncpy(seen[nseen++], clients[i].room, MAX_ROOM_LEN - 1);
                if (!first) strncat(list, ",", sizeof list - strlen(list) - 1);
                strncat(list, clients[i].room, sizeof list - strlen(list) - 1);
                first = 0;
            }
            pthread_mutex_unlock(&clients_mtx);

            send_msg(c->ssl, list);
        }

        /* ── NICK (change) ──────────────────────────── */
        else if (strncmp(buf, "NICK ", 5) == 0) {
            char newn[MAX_NICK_LEN];
            snprintf(newn, sizeof newn, "%s", buf + 5);
            for (char *p = newn + strlen(newn) - 1;
                 p >= newn && (*p == ' ' || *p == '\n' || *p == '\r'); p--)
                *p = '\0';

            if (!valid_nick(newn)) {
                send_msg(c->ssl, "ERROR Invalid nickname"); continue;
            }

            pthread_mutex_lock(&clients_mtx);
            int taken = nick_taken(newn);
            char oldn[MAX_NICK_LEN], room[MAX_ROOM_LEN];
            strncpy(oldn, c->nick, sizeof oldn);
            strncpy(room, c->room, sizeof room);
            if (!taken) strncpy(c->nick, newn, MAX_NICK_LEN - 1);
            pthread_mutex_unlock(&clients_mtx);

            if (taken) { send_msg(c->ssl, "ERROR Nickname taken"); continue; }

            snprintf(out, sizeof out, "OK Nickname changed to %s", newn);
            send_msg(c->ssl, out);
            snprintf(out, sizeof out, "SYSTEM %s is now known as %s", oldn, newn);
            broadcast_room(room, out, c->ssl);
        }

        /* ── QUIT ───────────────────────────────────── */
        else if (strcmp(buf, "QUIT") == 0) {
            send_msg(c->ssl, "OK Goodbye");
            break;
        }

        else {
            send_msg(c->ssl, "ERROR Unknown command");
        }
    }

done:
    client_cleanup(c);
    return NULL;
}

/* ── SSL setup ──────────────────────────────────────────────────────── */
static SSL_CTX *create_ssl_ctx(void) {
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) { ERR_print_errors_fp(stderr); return NULL; }

    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);

    if (SSL_CTX_use_certificate_file(ctx, CERT_FILE, SSL_FILETYPE_PEM) <= 0) {
        ERR_print_errors_fp(stderr); SSL_CTX_free(ctx); return NULL;
    }
    if (SSL_CTX_use_PrivateKey_file(ctx, KEY_FILE, SSL_FILETYPE_PEM) <= 0) {
        ERR_print_errors_fp(stderr); SSL_CTX_free(ctx); return NULL;
    }
    if (!SSL_CTX_check_private_key(ctx)) {
        fprintf(stderr, "Private key mismatch\n"); SSL_CTX_free(ctx); return NULL;
    }
    return ctx;
}

/* ── Signal handler ─────────────────────────────────────────────────── */
static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

/* ── main ───────────────────────────────────────────────────────────── */
int main(void) {
    signal(SIGINT,  handle_signal);
    signal(SIGTERM, handle_signal);
    signal(SIGPIPE, SIG_IGN);

    /* Init OpenSSL */
    SSL_library_init();
    SSL_load_error_strings();
    OpenSSL_add_all_algorithms();

    g_ctx = create_ssl_ctx();
    if (!g_ctx) return 1;

    /* Init DB */
    if (db_init(DB_FILE) < 0) { SSL_CTX_free(g_ctx); return 1; }

    /* Init client table */
    memset(clients, 0, sizeof clients);
    for (int i = 0; i < MAX_CLIENTS; i++) clients[i].fd = -1;

    /* Create listening socket */
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }

    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);

    struct sockaddr_in sa = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port        = htons(SERVER_PORT)
    };
    if (bind(srv, (struct sockaddr *)&sa, sizeof sa) < 0) {
        perror("bind"); return 1;
    }
    if (listen(srv, BACKLOG) < 0) { perror("listen"); return 1; }

    printf("[server] Listening on port %d (TLS)\n", SERVER_PORT);

    while (g_running) {
        struct sockaddr_in ca;
        socklen_t calen = sizeof ca;
        int cfd = accept(srv, (struct sockaddr *)&ca, &calen);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            continue;
        }

        /* Find a free slot */
        pthread_mutex_lock(&clients_mtx);
        int slot = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!clients[i].active && clients[i].fd < 0) { slot = i; break; }
        }
        if (slot < 0) {
            pthread_mutex_unlock(&clients_mtx);
            fprintf(stderr, "[server] Max clients reached, rejecting\n");
            close(cfd);
            continue;
        }

        /* TLS handshake */
        SSL *ssl = SSL_new(g_ctx);
        SSL_set_fd(ssl, cfd);
        if (SSL_accept(ssl) <= 0) {
            ERR_print_errors_fp(stderr);
            SSL_free(ssl);
            close(cfd);
            pthread_mutex_unlock(&clients_mtx);
            continue;
        }

        clients[slot].fd     = cfd;
        clients[slot].ssl    = ssl;
        clients[slot].active = 1;
        clients[slot].nick[0] = '\0';
        strncpy(clients[slot].room, DEFAULT_ROOM, MAX_ROOM_LEN - 1);
        clients[slot].addr   = ca;
        pthread_mutex_unlock(&clients_mtx);

        pthread_t tid;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_create(&tid, &attr, client_thread, &clients[slot]);
        pthread_attr_destroy(&attr);
    }

    printf("[server] Shutting down\n");
    close(srv);
    db_close();
    SSL_CTX_free(g_ctx);
    return 0;
}
