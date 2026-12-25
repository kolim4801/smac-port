/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifdef _WIN32
#ifndef _CRT_RAND_S
#define _CRT_RAND_S
#endif
#else
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#endif

#include "net/matchmaker.h"
#include "net/net_internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
typedef int mm_socklen;
#else
#include <time.h>
#ifdef __linux__
#include <sys/random.h>
#endif
typedef socklen_t mm_socklen;
#endif

enum { MM_IO_TIMEOUT_MS = 2000 };

#ifdef MSG_NOSIGNAL
static const int mm_send_flags = MSG_NOSIGNAL;
#else
static const int mm_send_flags = 0;
#endif

static int64_t mm_now_ms(void) {
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

static int64_t mm_now_sec(void) {
    return mm_now_ms() / 1000;
}

static int mm_interrupted(void) {
#ifdef _WIN32
    return WSAGetLastError() == WSAEINTR;
#else
    return errno == EINTR;
#endif
}

static int mm_wait_io(intptr_t fd, int write, int64_t deadline) {
    int64_t left = deadline - mm_now_ms();
    if (left <= 0) return -1;

    int ready = 0;
    int rc = smac_net_i_poll1(fd, !write, write, (int)left,
                              write ? NULL : &ready, write ? &ready : NULL, NULL);
    return rc > 0 && ready ? 0 : -1;
}

static int send_all_until(intptr_t fd, const char *buf, size_t len, int64_t deadline) {
#ifndef MSG_NOSIGNAL
    smac_net_i_nosigpipe((smac_sys_sock)fd);
#endif
    while (len > 0) {
        if (mm_now_ms() >= deadline) return -1;
        int n = (int)send((smac_sys_sock)fd, buf, (int)len, mm_send_flags);
        if (n > 0) {
            buf += n;
            len -= (size_t)n;
        } else if (n == 0 || (!smac_net_i_wouldblock() && !mm_interrupted()) ||
                   mm_wait_io(fd, 1, deadline) != 0) {
            return -1;
        }
    }
    return 0;
}

static int send_all(intptr_t fd, const char *buf, size_t len) {
    return send_all_until(fd, buf, len, mm_now_ms() + MM_IO_TIMEOUT_MS);
}

static int mm_queue_tx(smac_mm_client *client, const char *data, size_t len) {
    if (client->tx_pos > 0) {
        client->tx_len -= client->tx_pos;
        memmove(client->tx, client->tx + client->tx_pos, client->tx_len);
        client->tx_pos = 0;
    }
    if (len > sizeof client->tx - client->tx_len) return -1;
    memcpy(client->tx + client->tx_len, data, len);
    client->tx_len += len;
    return 0;
}

static int mm_reply(smac_mm_client *client, const char *line) {
    return mm_queue_tx(client, line, strlen(line));
}

static int mm_flush_tx(smac_mm_client *client) {
    if (client->tx_pos < client->tx_len) {
        int n = (int)send((smac_sys_sock)client->fd, client->tx + client->tx_pos,
                          (int)(client->tx_len - client->tx_pos), mm_send_flags);
        if (n <= 0) {
            return n < 0 && (smac_net_i_wouldblock() || mm_interrupted()) ? 0 : -1;
        }
        client->tx_pos += (size_t)n;
        if (client->tx_pos < client->tx_len) return 0;
    }
    client->tx_pos = client->tx_len = 0;
    return client->close_after_tx ? -1 : 0;
}

static int mm_generate_token(char token[SMAC_MATCHMAKER_TOKEN_LEN + 1]) {
    unsigned char bytes[SMAC_MATCHMAKER_TOKEN_LEN / 2];
#ifdef _WIN32
    unsigned int random_words[sizeof bytes / sizeof(unsigned int)];
    for (size_t i = 0; i < sizeof random_words / sizeof random_words[0]; ++i) {
        if (rand_s(&random_words[i]) != 0) return -1;
    }
    memcpy(bytes, random_words, sizeof bytes);
#elif defined(__linux__)
    size_t used = 0;
    while (used < sizeof bytes) {
        ssize_t n = getrandom(bytes + used, sizeof bytes - used, GRND_NONBLOCK);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        used += (size_t)n;
    }
#else
    arc4random_buf(bytes, sizeof bytes);
#endif
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof bytes; ++i) {
        token[2 * i] = hex[bytes[i] >> 4];
        token[2 * i + 1] = hex[bytes[i] & 15u];
    }
    token[SMAC_MATCHMAKER_TOKEN_LEN] = '\0';
    return 0;
}

static int mm_valid_token(const char *token) {
    return token && strspn(token, "0123456789abcdef") == SMAC_MATCHMAKER_TOKEN_LEN &&
           token[SMAC_MATCHMAKER_TOKEN_LEN] == '\0';
}

static int mm_token_matches(const char *token, const char *expected) {
    if (strlen(token) != SMAC_MATCHMAKER_TOKEN_LEN) return 0;
    volatile unsigned int diff = 0;
    for (size_t i = 0; i < SMAC_MATCHMAKER_TOKEN_LEN; ++i) {
        diff |= (unsigned char)token[i] ^ (unsigned char)expected[i];
    }
    return diff == 0;
}

static int mm_space(char ch) {
    return ch == ' ' || ch == '\t';
}

static char *mm_token(char **cursor) {
    char *start = *cursor;
    while (mm_space(*start)) ++start;
    char *end = start;
    while (*end && !mm_space(*end)) ++end;
    if (*end) *end++ = '\0';
    *cursor = end;
    return start;
}

static int mm_at_end(const char *cursor) {
    while (mm_space(*cursor)) ++cursor;
    return *cursor == '\0';
}

static int mm_uint(const char *token, uint32_t *out) {
    if (!*token) return -1;
    uint32_t value = 0;
    for (; *token; ++token) {
        if (*token < '0' || *token > '9') return -1;
        uint32_t digit = (uint32_t)(*token - '0');
        if (value > (UINT32_MAX - digit) / 10u) return -1;
        value = value * 10u + digit;
    }
    *out = value;
    return 0;
}

static int mm_valid_room(uint32_t port, uint32_t cur, uint32_t max,
                         const char *ruleset) {
    return port > 0 && port <= UINT16_MAX && max > 0 && max <= 7 && cur <= max &&
           ruleset && (strcmp(ruleset, "smac") == 0 || strcmp(ruleset, "smax") == 0);
}

static void mm_name(char out[SMAC_MATCHMAKER_NAME_MAX], const char *name) {
    size_t len = 0;
    if (name) {
        for (; *name && len < SMAC_MATCHMAKER_NAME_MAX - 1; ++name) {
            unsigned char ch = (unsigned char)*name;
            if (ch < 32 || ch > 126) ch = ' ';
            if (len != 0 || ch != ' ') out[len++] = (char)ch;
        }
    }
    while (len != 0 && out[len - 1] == ' ') --len;
    if (len == 0) {
        memcpy(out, "Game", sizeof "Game");
    } else {
        out[len] = '\0';
    }
}

static int mm_stale(int64_t seen, int64_t now, int64_t ttl) {
    return now >= seen && (ttl < 0 || (uint64_t)now - (uint64_t)seen > (uint64_t)ttl);
}

int smac_matchmaker_start(smac_matchmaker *mm, uint16_t port) {
    if (!mm) return -1;
    memset(mm, 0, sizeof *mm);
    mm->max_rooms_per_host = SMAC_MATCHMAKER_MAX_ROOMS_PER_HOST;
    mm->listen_fd = SMAC_SOCK_BAD;
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_CLIENTS; ++i) {
        mm->clients[i].fd = SMAC_SOCK_BAD;
    }
    if (smac_net_init() != 0) return -1;

    smac_sys_sock sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    intptr_t fd = (intptr_t)sock;
    if (fd != SMAC_SOCK_BAD) {
        const int reuse = 1;
        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);
        mm_socklen len = (mm_socklen)sizeof addr;
        if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse,
                       (mm_socklen)sizeof reuse) == 0 &&
            bind(sock, (struct sockaddr *)&addr, len) == 0 &&
            listen(sock, 16) == 0 && smac_net_i_nonblock(sock) == 0 &&
            getsockname(sock, (struct sockaddr *)&addr, &len) == 0) {
            mm->listen_fd = fd;
            mm->port = ntohs(addr.sin_port);
            mm->ttl_sec = SMAC_MATCHMAKER_TTL_SEC;
            mm->next_id = 1;
            mm->running = 1;
            return 0;
        }
    }
    smac_net_i_close(&fd);
    smac_net_shutdown();
    return -1;
}

uint16_t smac_matchmaker_port(const smac_matchmaker *mm) {
    return mm && mm->running ? mm->port : 0;
}

void smac_matchmaker_expire(smac_matchmaker *mm, int64_t now_sec) {
    if (!mm) return;
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_ROOMS; ++i) {
        smac_mm_room *room = &mm->rooms[i];
        if (room->active && mm_stale(room->last_seen_sec, now_sec, mm->ttl_sec)) {
            room->active = 0;
        }
    }
}

static void mm_drop_client(smac_mm_client *client) {
    smac_net_i_close(&client->fd);
    client->active = 0;
}

void smac_matchmaker_stop(smac_matchmaker *mm) {
    if (!mm || !mm->running) return;
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_CLIENTS; ++i) {
        mm_drop_client(&mm->clients[i]);
    }
    smac_net_i_close(&mm->listen_fd);
    mm->running = 0;
    smac_net_shutdown();
}

static smac_mm_room *mm_find_room(smac_matchmaker *mm, uint32_t id) {
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_ROOMS; ++i) {
        smac_mm_room *room = &mm->rooms[i];
        if (room->active && room->id == id) return room;
    }
    return NULL;
}

static int mm_register_room(smac_matchmaker *mm, smac_mm_client *client,
                            char *args, int64_t now) {
    uint32_t port, cur, max;
    if (mm_uint(mm_token(&args), &port) != 0 ||
        mm_uint(mm_token(&args), &cur) != 0 ||
        mm_uint(mm_token(&args), &max) != 0) {
        return mm_reply(client, "ERR bad_request\n");
    }
    const char *ruleset = mm_token(&args);
    if (!mm_valid_room(port, cur, max, ruleset)) {
        return mm_reply(client, "ERR bad_request\n");
    }
    size_t i = 0;
    while (i < SMAC_MATCHMAKER_MAX_ROOMS && mm->rooms[i].active) ++i;
    if (i == SMAC_MATCHMAKER_MAX_ROOMS) return mm_reply(client, "ERR full\n");

    size_t host_count = 0;
    for (size_t j = 0; j < SMAC_MATCHMAKER_MAX_ROOMS; ++j) {
        smac_mm_room *room = &mm->rooms[j];
        if (room->active && strcmp(room->host, client->host) == 0) ++host_count;
    }
    if (mm->max_rooms_per_host > 0 && host_count >= mm->max_rooms_per_host)
        return mm_reply(client, "ERR quota\n");

    smac_mm_room *room = &mm->rooms[i];
    *room = (smac_mm_room){0};
    if (mm_generate_token(room->token) != 0) return mm_reply(client, "ERR unavailable\n");

    uint32_t id;
    do {
        id = mm->next_id++;
    } while (id == 0 || mm_find_room(mm, id));

    char reply[sizeof "OK 4294967295 \n" + SMAC_MATCHMAKER_TOKEN_LEN];
    snprintf(reply, sizeof reply, "OK %" PRIu32 " %s\n", id, room->token);
    if (mm_reply(client, reply) != 0) return -1;

    room->id = id;
    strcpy(room->host, client->host);
    room->port = (uint16_t)port;
    room->cur_players = (uint8_t)cur;
    room->max_players = (uint8_t)max;
    strcpy(room->ruleset, ruleset);
    mm_name(room->name, args);
    room->last_seen_sec = now;
    room->active = 1;
    return 0;
}

static int mm_list_rooms(const smac_matchmaker *mm, smac_mm_client *client) {
    unsigned count = 0;
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_ROOMS; ++i) {
        if (mm->rooms[i].active) ++count;
    }

    char reply[SMAC_MATCHMAKER_TX_MAX];
    int len = snprintf(reply, sizeof reply, "ROOMS %u\n", count);
    if (len < 0 || (size_t)len >= sizeof reply) return -1;
    size_t used = (size_t)len;
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_ROOMS; ++i) {
        const smac_mm_room *room = &mm->rooms[i];
        if (!room->active) continue;
        len = snprintf(reply + used, sizeof reply - used,
                       "ROOM %" PRIu32 " %s %u %u %u %s %s\n", room->id, room->host,
                       (unsigned)room->port, (unsigned)room->cur_players,
                       (unsigned)room->max_players, room->ruleset, room->name);
        if (len < 0 || (size_t)len >= sizeof reply - used) return -1;
        used += (size_t)len;
    }
    return mm_queue_tx(client, reply, used);
}

static int mm_command(smac_matchmaker *mm, smac_mm_client *client, int64_t now) {
    char *args = client->rx;
    const char *cmd = mm_token(&args);
    if (strcmp(cmd, "REGISTER") == 0) return mm_register_room(mm, client, args, now);
    if (strcmp(cmd, "LIST") == 0 && mm_at_end(args)) return mm_list_rooms(mm, client);
    if (strcmp(cmd, "QUIT") == 0 && mm_at_end(args)) {
        if (mm_reply(client, "BYE\n") != 0) return -1;
        client->close_after_tx = 1;
        return 0;
    }
    int heartbeat = strcmp(cmd, "HEARTBEAT") == 0;
    if (heartbeat || strcmp(cmd, "UNREGISTER") == 0) {
        uint32_t id;
        if (mm_uint(mm_token(&args), &id) == 0) {
            const char *token = mm_token(&args);
            uint32_t cur = 0;
            int has_cur = !mm_at_end(args);
            if (has_cur && (!heartbeat || mm_uint(mm_token(&args), &cur) != 0))
                return mm_reply(client, "ERR bad_request\n");
            if (!mm_at_end(args)) return mm_reply(client, "ERR bad_request\n");
            smac_mm_room *room = mm_find_room(mm, id);
            if (!room) return mm_reply(client, "ERR not_found\n");
            if (!mm_token_matches(token, room->token)) return mm_reply(client, "ERR unauthorized\n");
            if (heartbeat) {
                if (has_cur && cur > room->max_players) return mm_reply(client, "ERR bad_request\n");
                if (has_cur) room->cur_players = (uint8_t)cur;
                room->last_seen_sec = now;
            } else {
                room->active = 0;
            }
            return mm_reply(client, "OK\n");
        }
    }
    return mm_reply(client, "ERR bad_request\n");
}

static int mm_read_client(smac_matchmaker *mm, smac_mm_client *client, int64_t now) {
    char buf[SMAC_MATCHMAKER_LINE_MAX];
    int n = (int)recv((smac_sys_sock)client->fd, buf, (int)sizeof buf, 0);
    if (n < 0 && (smac_net_i_wouldblock() || mm_interrupted())) return 0;
    if (n < 0) return -1;
    if (n == 0) {
        client->close_after_tx = 1;
        return mm_flush_tx(client);
    }
    client->last_activity_sec = now;

    for (int i = 0; i < n; ++i) {
        char ch = buf[i];
        if (ch == '\n') {
            int rc;
            if (client->drop_line) {
                rc = mm_reply(client, "ERR line_too_long\n");
            } else {
                if (client->rx_len > 0 && client->rx[client->rx_len - 1] == '\r') {
                    --client->rx_len;
                }
                client->rx[client->rx_len] = '\0';
                rc = mm_command(mm, client, now);
            }
            client->rx_len = 0;
            client->drop_line = 0;
            client->line_start_sec = 0;
            if (rc != 0) return -1;
            if (client->close_after_tx) break;
        } else if (!client->drop_line) {
            if (client->rx_len == 0) client->line_start_sec = now;
            if (client->rx_len == SMAC_MATCHMAKER_LINE_MAX) {
                client->drop_line = 1;
            } else {
                /* Keep embedded NULs from ending parsing early. */
                client->rx[client->rx_len++] = ch == '\0' ? '\x01' : ch;
            }
        }
    }
    return mm_flush_tx(client);
}

static void mm_accept_clients(smac_matchmaker *mm, int64_t now) {
    for (size_t attempt = 0; attempt < SMAC_MATCHMAKER_MAX_CLIENTS; ++attempt) {
        struct sockaddr_in peer;
        mm_socklen len = (mm_socklen)sizeof peer;
        smac_sys_sock sock = accept((smac_sys_sock)mm->listen_fd,
                                    (struct sockaddr *)&peer, &len);
        intptr_t fd = (intptr_t)sock;
        if (fd == SMAC_SOCK_BAD) return;
        char host[64];
        if (!inet_ntop(AF_INET, &peer.sin_addr, host, sizeof host)) {
            smac_net_i_close(&fd);
            continue;
        }
        size_t host_clients = 0;
        for (size_t k = 0; k < SMAC_MATCHMAKER_MAX_CLIENTS; ++k) {
            if (mm->clients[k].active && strcmp(mm->clients[k].host, host) == 0)
                ++host_clients;
        }
        if (host_clients >= SMAC_MATCHMAKER_MAX_CLIENTS_PER_HOST) {
            smac_net_i_close(&fd);
            continue;
        }
        size_t i = 0;
        while (i < SMAC_MATCHMAKER_MAX_CLIENTS && mm->clients[i].active) ++i;
        if (i < SMAC_MATCHMAKER_MAX_CLIENTS && smac_net_i_nonblock(sock) == 0) {
            smac_mm_client *client = &mm->clients[i];
            {
                strcpy(client->host, host);
                smac_net_i_nosigpipe(sock);
                client->fd = fd;
                client->rx_len = 0;
                client->drop_line = 0;
                client->tx_pos = client->tx_len = 0;
                client->close_after_tx = 0;
                client->last_activity_sec = now;
                client->line_start_sec = 0;
                client->active = 1;
                continue;
            }
        }
        smac_net_i_close(&fd);
    }
}

int smac_matchmaker_poll(smac_matchmaker *mm, int timeout_ms) {
    if (!mm || !mm->running) return -1;

#ifdef _WIN32
    WSAPOLLFD pfds[1 + SMAC_MATCHMAKER_MAX_CLIENTS];
#else
    struct pollfd pfds[1 + SMAC_MATCHMAKER_MAX_CLIENTS];
#endif
    smac_mm_client *clients[SMAC_MATCHMAKER_MAX_CLIENTS];
    size_t count = 1;
    pfds[0].fd = (smac_sys_sock)mm->listen_fd;
    pfds[0].events = POLLIN;
    pfds[0].revents = 0;

    int64_t now = mm_now_sec();
    smac_matchmaker_expire(mm, now);
    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_CLIENTS; ++i) {
        smac_mm_client *client = &mm->clients[i];
        if (!client->active) continue;
        if (mm_stale(client->last_activity_sec, now, mm->ttl_sec) ||
            ((client->rx_len > 0 || client->drop_line) && client->line_start_sec > 0 &&
             mm_stale(client->line_start_sec, now, SMAC_MATCHMAKER_LINE_TIMEOUT_SEC))) {
            mm_drop_client(client);
            continue;
        }
        clients[count - 1] = client;
        pfds[count].fd = (smac_sys_sock)client->fd;
        pfds[count].events = (client->close_after_tx ? 0 : POLLIN) |
                             (client->tx_len > client->tx_pos ? POLLOUT : 0);
        pfds[count].revents = 0;
        ++count;
    }

#ifdef _WIN32
    int rc = WSAPoll(pfds, (ULONG)count, timeout_ms < 0 ? -1 : timeout_ms);
#else
    int rc = poll(pfds, (nfds_t)count, timeout_ms);
#endif
    if (rc < 0) return mm_interrupted() ? 0 : -1;
    if (pfds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) return -1;

    now = mm_now_sec();
    smac_matchmaker_expire(mm, now);
    for (size_t i = 1; i < count; ++i) {
        smac_mm_client *client = clients[i - 1];
        short events = pfds[i].revents;
        if (mm_stale(client->last_activity_sec, now, mm->ttl_sec) ||
            ((client->rx_len > 0 || client->drop_line) && client->line_start_sec > 0 &&
             mm_stale(client->line_start_sec, now, SMAC_MATCHMAKER_LINE_TIMEOUT_SEC)) ||
            (events & (POLLERR | POLLNVAL)) ||
            ((events & POLLOUT) && mm_flush_tx(client) != 0) ||
            ((events & POLLIN) && !client->close_after_tx && mm_read_client(mm, client, now) != 0) ||
            ((events & POLLHUP) && !(events & POLLIN))) {
            mm_drop_client(client);
        }
    }
    if (pfds[0].revents & POLLIN) mm_accept_clients(mm, now);
    return 0;
}

int smac_matchmaker_resolve_ipv4(const char *host, char out_ip[64]) {
    if (!host || !*host || !out_ip || smac_net_init() != 0) return -1;
    struct in_addr addr;
    int rc = -1;
    if (inet_pton(AF_INET, host, &addr) != 1) {
        struct addrinfo hints = {0}, *addresses = NULL;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host, NULL, &hints, &addresses) != 0) goto done;
        addr = ((const struct sockaddr_in *)addresses->ai_addr)->sin_addr;
        freeaddrinfo(addresses);
    }
    if (inet_ntop(AF_INET, &addr, out_ip, 64) != NULL) rc = 0;
done:
    smac_net_shutdown();
    return rc;
}

static int mm_connect_until(const char *host, uint16_t port, intptr_t *out_fd, int64_t deadline) {
    if (!host || !*host || !port || !out_fd || smac_net_init() != 0) return -1;
    *out_fd = SMAC_SOCK_BAD;
    char service[6];
    snprintf(service, sizeof service, "%u", (unsigned)port);
    struct addrinfo hints = {0}, *addresses = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct sockaddr_in numeric_addr = {0};
    struct addrinfo numeric_ai = {0};
    numeric_addr.sin_family = AF_INET;
    numeric_addr.sin_port = htons(port);
    int numeric = inet_pton(AF_INET, host, &numeric_addr.sin_addr) == 1;
    if (numeric) {
        numeric_ai.ai_family = AF_INET;
        numeric_ai.ai_socktype = SOCK_STREAM;
        numeric_ai.ai_protocol = IPPROTO_TCP;
        numeric_ai.ai_addr = (struct sockaddr *)&numeric_addr;
        numeric_ai.ai_addrlen = sizeof numeric_addr;
        addresses = &numeric_ai;
    } else if (getaddrinfo(host, service, &hints, &addresses) != 0) {
        smac_net_shutdown();
        return -1;
    }
    for (struct addrinfo *ai = addresses; ai; ai = ai->ai_next) {
        if (mm_now_ms() >= deadline) break;
        smac_sys_sock sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        intptr_t fd = (intptr_t)sock;
        if (fd == SMAC_SOCK_BAD) continue;
        if (smac_net_i_nonblock(sock) == 0) {
            int rc = connect(sock, ai->ai_addr, (mm_socklen)ai->ai_addrlen);
            if (rc == 0 || ((smac_net_i_wouldblock() || mm_interrupted()) &&
                            mm_wait_io(fd, 1, deadline) == 0)) {
                int error = 0;
                mm_socklen len = (mm_socklen)sizeof error;
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, (char *)&error, &len) == 0 &&
                    error == 0) {
                    *out_fd = fd;
                    break;
                }
            }
        }
        smac_net_i_close(&fd);
    }
    if (!numeric) freeaddrinfo(addresses);
    if (*out_fd == SMAC_SOCK_BAD) {
        smac_net_shutdown();
        return -1;
    }
    return 0;
}

static int mm_connect(const char *host, uint16_t port, intptr_t *out_fd) {
    return mm_connect_until(host, port, out_fd, mm_now_ms() + MM_IO_TIMEOUT_MS);
}

static int mm_recv_line(intptr_t fd, char *out, size_t out_sz, int64_t deadline) {
    size_t len = 0;
    if (!out_sz) return -1;
    for (;;) {
        char ch;
        if (mm_now_ms() >= deadline) return -1;
        int n = (int)recv((smac_sys_sock)fd, &ch, 1, 0);
        if (n == 1) {
            if (ch == '\n') {
                if (len && out[len - 1] == '\r') --len;
                out[len] = '\0';
                return 0;
            }
            if (ch == '\0' || len == out_sz - 1) return -1;
            out[len++] = ch;
        } else if (n == 0 || (!smac_net_i_wouldblock() && !mm_interrupted()) ||
                   mm_wait_io(fd, 0, deadline) != 0) {
            return -1;
        }
    }
}

static void mm_disconnect(intptr_t *fd) {
    (void)send_all(*fd, "QUIT\n", sizeof "QUIT\n" - 1);
    smac_net_i_close(fd);
    smac_net_shutdown();
}

int smac_matchmaker_register(const char *lobby_host, uint16_t lobby_port,
                             uint16_t game_port, uint8_t cur_players,
                             uint8_t max_players, const char *ruleset,
                             const char *name, uint32_t *out_room_id,
                             char *out_token, size_t out_token_sz) {
    if (!out_token || out_token_sz <= SMAC_MATCHMAKER_TOKEN_LEN ||
        !mm_valid_room(game_port, cur_players, max_players, ruleset)) return -1;
    char clean_name[SMAC_MATCHMAKER_NAME_MAX], line[SMAC_MATCHMAKER_LINE_MAX + 1];
    mm_name(clean_name, name);
    intptr_t fd;
    if (mm_connect(lobby_host, lobby_port, &fd) != 0) return -1;
    int len = snprintf(line, sizeof line, "REGISTER %u %u %u %s %s\n",
                       (unsigned)game_port, (unsigned)cur_players,
                       (unsigned)max_players, ruleset, clean_name);
    int rc = -1;
    if (len > 0 && (size_t)len < sizeof line && send_all(fd, line, (size_t)len) == 0 &&
        mm_recv_line(fd, line, sizeof line, mm_now_ms() + MM_IO_TIMEOUT_MS) == 0) {
        char *cursor = line;
        const char *cmd = mm_token(&cursor);
        uint32_t id;
        if (strcmp(cmd, "OK") == 0 && mm_uint(mm_token(&cursor), &id) == 0 && id > 0) {
            const char *token = mm_token(&cursor);
            if (mm_valid_token(token) && mm_at_end(cursor)) {
                if (out_room_id) *out_room_id = id;
                memcpy(out_token, token, SMAC_MATCHMAKER_TOKEN_LEN + 1);
                rc = 0;
            }
        }
    }
    mm_disconnect(&fd);
    return rc;
}

static int mm_room_command(const char *host, uint16_t port, uint32_t id,
                           const char *token, const char *command, int cur_players) {
    if (!id || !mm_valid_token(token)) return -1;
    const int64_t deadline = mm_now_ms() + MM_IO_TIMEOUT_MS;
    intptr_t fd;
    if (mm_connect_until(host, port, &fd, deadline) != 0) return -1;
    char line[SMAC_MATCHMAKER_LINE_MAX + 1];
    int len = cur_players >= 0
        ? snprintf(line, sizeof line, "%s %" PRIu32 " %s %u\n", command, id, token, (unsigned)cur_players)
        : snprintf(line, sizeof line, "%s %" PRIu32 " %s\n", command, id, token);
    int rc = -1;
    if (len > 0 && (size_t)len < sizeof line && send_all_until(fd, line, (size_t)len, deadline) == 0 &&
        mm_recv_line(fd, line, sizeof line, deadline) == 0) {
        char *cursor = line;
        if (strcmp(mm_token(&cursor), "OK") == 0 && mm_at_end(cursor)) rc = 0;
    }
    (void)send_all_until(fd, "QUIT\n", sizeof "QUIT\n" - 1, deadline);
    smac_net_i_close(&fd);
    smac_net_shutdown();
    return rc;
}

int smac_matchmaker_heartbeat(const char *lobby_host, uint16_t lobby_port,
                              uint32_t room_id, const char *token, uint8_t cur_players) {
    if (cur_players > 7) return -1;
    return mm_room_command(lobby_host, lobby_port, room_id, token, "HEARTBEAT", cur_players);
}

int smac_matchmaker_unregister(const char *lobby_host, uint16_t lobby_port,
                               uint32_t room_id, const char *token) {
    return mm_room_command(lobby_host, lobby_port, room_id, token, "UNREGISTER", -1);
}

int smac_matchmaker_list(const char *lobby_host, uint16_t lobby_port,
                         smac_mm_room *out_rooms, size_t max_rooms,
                         size_t *out_count) {
    if (!out_count) return -1;
    *out_count = 0;
    if (max_rooms && !out_rooms) return -1;
    intptr_t fd;
    if (mm_connect(lobby_host, lobby_port, &fd) != 0) return -1;
    char line[SMAC_MATCHMAKER_LINE_MAX + 1];
    int rc = -1;
    size_t copied = 0;
    uint32_t count;
    int64_t deadline = mm_now_ms() + MM_IO_TIMEOUT_MS;
    if (send_all(fd, "LIST\n", sizeof "LIST\n" - 1) != 0 ||
        mm_recv_line(fd, line, sizeof line, deadline) != 0) goto done;
    char *cursor = line;
    if (strcmp(mm_token(&cursor), "ROOMS") != 0 ||
        mm_uint(mm_token(&cursor), &count) != 0 ||
        count > SMAC_MATCHMAKER_MAX_ROOMS || !mm_at_end(cursor)) goto done;
    for (uint32_t i = 0; i < count; ++i) {
        if (mm_recv_line(fd, line, sizeof line, deadline) != 0) goto done;
        cursor = line;
        if (strcmp(mm_token(&cursor), "ROOM") != 0) goto done;
        uint32_t id, port, cur, max;
        if (mm_uint(mm_token(&cursor), &id) != 0 || !id) goto done;
        const char *host = mm_token(&cursor);
        if (!*host || strlen(host) >= sizeof out_rooms[0].host ||
            mm_uint(mm_token(&cursor), &port) != 0 ||
            mm_uint(mm_token(&cursor), &cur) != 0 ||
            mm_uint(mm_token(&cursor), &max) != 0) goto done;
        const char *ruleset = mm_token(&cursor);
        if (!mm_valid_room(port, cur, max, ruleset)) goto done;
        while (mm_space(*cursor)) ++cursor;
        if (!*cursor) goto done;
        if (copied < max_rooms) {
            smac_mm_room room = {0};
            room.id = id;
            strcpy(room.host, host);
            room.port = (uint16_t)port;
            room.cur_players = (uint8_t)cur;
            room.max_players = (uint8_t)max;
            strcpy(room.ruleset, ruleset);
            mm_name(room.name, cursor);
            room.active = 1;
            out_rooms[copied++] = room;
        }
    }
    *out_count = copied;
    rc = 0;
done:
    mm_disconnect(&fd);
    return rc;
}
