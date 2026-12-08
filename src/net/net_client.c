/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "net/net_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int smac_net_client_connect(smac_net_client *c, const char *host, uint16_t port,
                            const char *player_name, uint8_t faction_id) {
    if (!c || !host || !*host || !port) return -1;
    if (smac_net_init() != 0) return -1;

    memset(c, 0, sizeof *c);
    c->fd = SMAC_SOCK_BAD;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        char port_str[16];
        snprintf(port_str, sizeof port_str, "%u", (unsigned int)port);
        if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
            if (res) freeaddrinfo(res);
            smac_net_shutdown();
            return -1;
        }
        struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
        addr.sin_addr = sin->sin_addr;
        freeaddrinfo(res);
    }

    smac_sys_sock sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == (smac_sys_sock)SMAC_SOCK_BAD) {
        smac_net_shutdown();
        return -1;
    }

    if (smac_net_i_nonblock(sock) != 0 ||
        smac_net_i_nodelay(sock) != 0) {
        intptr_t cfd = (intptr_t)sock;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }
    smac_net_i_nosigpipe(sock);

    c->fd = (intptr_t)sock;
    snprintf(c->player_name, sizeof c->player_name, "%.31s",
             player_name && *player_name ? player_name : "Commander");
    c->faction_id = faction_id;

    uint8_t hello_payload[33];
    memset(hello_payload, 0, sizeof hello_payload);
    memcpy(hello_payload, c->player_name, strlen(c->player_name));
    hello_payload[32] = c->faction_id;

    if (smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                SMAC_NET_MSG_HELLO, c->next_seq++, 0,
                                c->faction_id, 0, 0, 0,
                                hello_payload, 33) != 0) {
        smac_net_i_close(&c->fd);
        free(c->tx_buf);
        c->tx_buf = NULL;
        c->player_name[0] = '\0';
        smac_net_shutdown();
        return -1;
    }

    int cr = connect((smac_sys_sock)c->fd, (struct sockaddr *)&addr, sizeof addr);
    if (cr == 0) {
        c->connected = 1;
        (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
    } else if (smac_net_i_wouldblock()) {
        c->connecting = 1;
    } else {
        smac_net_i_close(&c->fd);
        free(c->tx_buf);
        c->tx_buf = NULL;
        c->player_name[0] = '\0';
        smac_net_shutdown();
        return -1;
    }

    return 0;
}

int smac_net_client_poll(smac_net_client *c, const smac_rules *rules_opt,
                         smac_world *world_opt, int timeout_ms) {
    if (!c || c->fd == SMAC_SOCK_BAD || (!c->connected && !c->connecting)) return -1;

    int can_read = 0, can_write = 0, has_err = 0;
    int want_write = (c->connecting || c->tx_len > 0);
    int pr = smac_net_i_poll1(c->fd, 1, want_write, timeout_ms, &can_read, &can_write, &has_err);
    if (pr < 0) return -1;

    if (c->connecting && (can_write || has_err)) {
        int err = 0;
        socklen_t slen = sizeof err;
        if (getsockopt((smac_sys_sock)c->fd, SOL_SOCKET, SO_ERROR, (char *)&err, &slen) == 0 && err == 0) {
            c->connecting = 0;
            c->connected = 1;
            (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
        } else {
            smac_net_client_disconnect(c);
            return -1;
        }
    }

    int processed = 0;
    int eof = 0;

    if (c->connected) {
        if (can_write && c->tx_len > 0) {
            if (!smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len)) eof = 1;
        }
        if (can_read) {
            if (!smac_net_i_pump_rx(c->fd, &c->rx_buf, &c->rx_len, &c->rx_cap)) eof = 1;
        }
        if (c->connected && has_err && !can_read) {
            eof = 1;
        }

        int got_bye = 0;
        smac_net_parsed_frame pf;
        const uint8_t *payload = NULL;
        int peek;
        while ((peek = smac_net_i_peek_frame(c->rx_buf, c->rx_len, &pf, &payload)) > 0) {
            switch (pf.msg_type) {
                case SMAC_NET_MSG_WELCOME:
                    if (pf.payload_len >= 1) c->slot = payload[0];
                    c->connected = 1;
                    break;
                case SMAC_NET_MSG_START_GAME:
                    c->started = 1;
                    break;
                case SMAC_NET_MSG_CHAT: {
                    size_t n = pf.payload_len < 127 ? pf.payload_len : 127;
                    if (n > 0) memcpy(c->last_chat, payload, n);
                    c->last_chat[n] = '\0';
                    break;
                }
                case SMAC_NET_MSG_TURN_SYNC:
                    if (rules_opt && world_opt && pf.payload_len > 0) {
                        smac_world tmp = {0};
                        if (smac_world_load_native(payload, pf.payload_len, rules_opt, &tmp) == 0 &&
                            smac_world_hash(&tmp) == pf.world_hash) {
                            smac_world_free(world_opt);
                            *world_opt = tmp;
                            ++c->sync_count;
                        } else {
                            smac_world_free(&tmp);
                            c->desync_detected = 1;
                        }
                    } else if (!world_opt || !rules_opt) {
                        ++c->sync_count;
                    }
                    break;
                case SMAC_NET_MSG_PING:
                    (void)smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                                  SMAC_NET_MSG_PONG, c->next_seq++,
                                                  c->slot, c->faction_id, 0, 0, 0, NULL, 0);
                    (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
                    break;
                case SMAC_NET_MSG_BYE:
                    c->connected = 0;
                    got_bye = 1;
                    break;
                default:
                    break;
            }

            size_t consumed = SMAC_NET_HEADER_BYTES + pf.payload_len;
            c->rx_len -= consumed;
            if (c->rx_len > 0) {
                memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len);
            }
            processed++;
            if (got_bye) break;
        }

        if (peek < 0) {
            c->desync_detected = 1;
            smac_net_client_disconnect(c);
            return -1;
        }
    }

    if (eof) {
        c->connected = 0;
        if (processed == 0) return -1;
    }

    return processed;
}

int smac_net_client_send_ready(smac_net_client *c, int ready) {
    if (!c || (!c->connected && !c->connecting) || c->fd == SMAC_SOCK_BAD) return -1;
    c->ready = ready ? 1 : 0;
    uint8_t payload[1] = { c->ready };
    if (smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                SMAC_NET_MSG_READY, c->next_seq++,
                                c->slot, c->faction_id, 0, 0, 0,
                                payload, 1) != 0) {
        return -1;
    }
    (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
    return 0;
}

int smac_net_client_send_chat(smac_net_client *c, const char *msg) {
    if (!c || (!c->connected && !c->connecting) || c->fd == SMAC_SOCK_BAD) return -1;
    if (!msg) msg = "";
    size_t len = strlen(msg);
    if (len > 127) len = 127;
    if (smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                SMAC_NET_MSG_CHAT, c->next_seq++,
                                c->slot, c->faction_id, 0, 0, 0,
                                (const uint8_t *)msg, (uint32_t)len) != 0) {
        return -1;
    }
    (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
    return 0;
}

int smac_net_client_send_turn(smac_net_client *c, const smac_world *w) {
    if (!c || (!c->connected && !c->connecting) || c->fd == SMAC_SOCK_BAD || !w) return -1;
    uint8_t *buf = NULL;
    size_t len = 0;
    if (smac_world_save_native(w, &buf, &len) != 0) {
        return -1;
    }
    if (len > (size_t)SMAC_NET_MAX_PAYLOAD) { free(buf); return -1; }
    uint64_t hash = smac_world_hash(w);
    int res = smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                      SMAC_NET_MSG_TURN_SYNC, c->next_seq++,
                                      c->slot, c->faction_id, 0, w->turn, hash,
                                      buf, (uint32_t)len);
    free(buf);
    if (res != 0) return -1;
    (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
    return 0;
}

int smac_net_client_send_raw_turn(smac_net_client *c, uint32_t turn,
                                  uint64_t claimed_world_hash,
                                  const uint8_t *payload, uint32_t payload_len) {
    if (!c || (!c->connected && !c->connecting) || c->fd == SMAC_SOCK_BAD) return -1;
    if (smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                SMAC_NET_MSG_TURN_SYNC, c->next_seq++,
                                c->slot, c->faction_id, 0, turn, claimed_world_hash,
                                payload, payload_len) != 0) {
        return -1;
    }
    (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
    return 0;
}

void smac_net_client_disconnect(smac_net_client *c) {
    if (!c) return;

    int initialized = (c->connected || c->connecting || c->player_name[0] != '\0');

    if (initialized && c->fd != SMAC_SOCK_BAD) {
        if (c->connected || c->connecting) {
            (void)smac_net_i_append_frame(&c->tx_buf, &c->tx_len, &c->tx_cap,
                                          SMAC_NET_MSG_BYE, c->next_seq++,
                                          c->slot, c->faction_id, 0, 0, 0, NULL, 0);
            (void)smac_net_i_flush_tx(c->fd, &c->tx_buf, &c->tx_len);
        }
        smac_net_i_close(&c->fd);
    }

    free(c->rx_buf);
    free(c->tx_buf);
    memset(c, 0, sizeof *c);
    c->fd = SMAC_SOCK_BAD;

    if (initialized) smac_net_shutdown();
}

int smac_net_discover_start(smac_net_discover *d) {
    if (!d) return -1;
    if (smac_net_init() != 0) return -1;

    memset(d, 0, sizeof *d);
    d->udp_fd = SMAC_SOCK_BAD;

    smac_sys_sock sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == (smac_sys_sock)SMAC_SOCK_BAD) {
        smac_net_shutdown();
        return -1;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof reuse);
#if defined(SO_REUSEPORT) && !defined(_WIN32)
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, (const char *)&reuse, sizeof reuse);
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SMAC_NET_DISCOVER_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
        intptr_t cfd = (intptr_t)sock;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }

    if (smac_net_i_nonblock(sock) != 0) {
        intptr_t cfd = (intptr_t)sock;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }

    d->udp_fd = (intptr_t)sock;
    d->active = 1;
    return 0;
}

int smac_net_discover_poll(smac_net_discover *d, int timeout_ms) {
    if (!d || !d->active || d->udp_fd == SMAC_SOCK_BAD) return -1;

    int can_read = 0, can_write = 0, has_err = 0;
    int pr = smac_net_i_poll1(d->udp_fd, 1, 0, timeout_ms, &can_read, &can_write, &has_err);
    if (pr <= 0 || !can_read) return pr;

    int found = 0;
    for (;;) {
        uint8_t buf[128];
        struct sockaddr_in src;
        socklen_t slen = sizeof src;
        ssize_t n = recvfrom((smac_sys_sock)d->udp_fd, (char *)buf, sizeof buf, 0,
                             (struct sockaddr *)&src, &slen);
        if (n < 0) {
            if (smac_net_i_wouldblock()) break;
            break;
        }

        if (n == 44 && memcmp(buf, "SMACDISC", 8) == 0) {
            char ip_str[64];
            if (inet_ntop(AF_INET, &src.sin_addr, ip_str, sizeof ip_str) != NULL) {
                uint16_t port = smac_net_i_read_u16_le(buf + 8);
                uint8_t peer_count = buf[10];
                uint8_t max_peers = buf[11];
                char session[33];
                memcpy(session, buf + 12, 32);
                session[32] = '\0';

                int idx = -1;
                for (size_t i = 0; i < d->count; i++) {
                    if (d->entries[i].valid &&
                        strcmp(d->entries[i].host, ip_str) == 0 &&
                        d->entries[i].port == port) {
                        idx = (int)i;
                        break;
                    }
                }

                if (idx < 0 && d->count < 16) {
                    idx = (int)d->count++;
                }

                if (idx >= 0) {
                    smac_net_discover_entry *e = &d->entries[idx];
                    e->valid = 1;
                    snprintf(e->host, sizeof e->host, "%s", ip_str);
                    e->port = port;
                    e->peer_count = peer_count;
                    e->max_peers = max_peers;
                    snprintf(e->session_name, sizeof e->session_name, "%.31s", session);
                    found++;
                }
            }
        }
    }

    return found;
}

void smac_net_discover_stop(smac_net_discover *d) {
    if (!d) return;
    if (d->active) {
        if (d->udp_fd != SMAC_SOCK_BAD) {
            smac_net_i_close(&d->udp_fd);
        }
        smac_net_shutdown();
    }
    memset(d, 0, sizeof *d);
    d->udp_fd = SMAC_SOCK_BAD;
}
