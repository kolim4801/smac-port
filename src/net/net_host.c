/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "net/net_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void host_drop_peer(smac_net_host *h, size_t idx) {
    if (!h || idx >= SMAC_NET_MAX_PEERS) return;
    free(h->peers[idx].rx_buf);
    free(h->peers[idx].tx_buf);
    smac_net_i_close(&h->peers[idx].fd);
    memset(&h->peers[idx], 0, sizeof h->peers[idx]);
    h->peers[idx].fd = SMAC_SOCK_BAD;
}

static void host_relay_others(smac_net_host *h, int skip_idx, uint16_t type,
                              uint8_t slot, uint8_t fid, uint16_t flags,
                              uint32_t turn, uint64_t hash,
                              const uint8_t *payload, uint32_t plen) {
    if (!h) return;
    for (int j = 0; j < SMAC_NET_MAX_PEERS; ++j) {
        if (j != skip_idx && h->peers[j].fd != SMAC_SOCK_BAD && h->peers[j].info.active) {
            (void)smac_net_i_append_frame(&h->peers[j].tx_buf, &h->peers[j].tx_len, &h->peers[j].tx_cap,
                                        type, h->next_seq++, slot, fid, flags, turn, hash,
                                        payload, plen);
            (void)smac_net_i_flush_tx(h->peers[j].fd, &h->peers[j].tx_buf, &h->peers[j].tx_len);
        }
    }
}

int smac_net_host_start(smac_net_host *h, uint16_t port, const char *host_name, int enable_beacon) {
    if (!h) return -1;
    memset(h, 0, sizeof *h);
    h->listen_fd = SMAC_SOCK_BAD;
    h->udp_fd = SMAC_SOCK_BAD;
    for (size_t i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
        h->peers[i].fd = SMAC_SOCK_BAD;
    }

    if (smac_net_init() != 0) return -1;

    smac_sys_sock sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd == (smac_sys_sock)SMAC_SOCK_BAD) {
        smac_net_shutdown();
        return -1;
    }

    int opt = 1;
    (void)setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof opt);

    if (smac_net_i_nonblock(sfd) != 0) {
        intptr_t cfd = (intptr_t)sfd;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof bind_addr);
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons(port);

    if (bind(sfd, (struct sockaddr *)&bind_addr, sizeof bind_addr) != 0 ||
        listen(sfd, 16) != 0) {
        intptr_t cfd = (intptr_t)sfd;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }

    socklen_t slen = sizeof bind_addr;
    if (getsockname(sfd, (struct sockaddr *)&bind_addr, &slen) != 0) {
        intptr_t cfd = (intptr_t)sfd;
        smac_net_i_close(&cfd);
        smac_net_shutdown();
        return -1;
    }

    h->listen_fd = (intptr_t)sfd;
    h->port = ntohs(bind_addr.sin_port);

    snprintf(h->host_name, sizeof h->host_name, "%.31s",
             (host_name && *host_name) ? host_name : "ChironHost");

    if (enable_beacon) {
        smac_sys_sock ufd = socket(AF_INET, SOCK_DGRAM, 0);
        if (ufd != (smac_sys_sock)SMAC_SOCK_BAD) {
            int bopt = 1;
            (void)setsockopt(ufd, SOL_SOCKET, SO_BROADCAST, (const char *)&bopt, sizeof bopt);
            if (smac_net_i_nonblock(ufd) == 0) {
                h->udp_fd = (intptr_t)ufd;
            } else {
                intptr_t cufd = (intptr_t)ufd;
                smac_net_i_close(&cufd);
            }
        }
    }

    h->enable_beacon = enable_beacon ? 1u : 0u;
    h->running = 1;
    return 0;
}

uint16_t smac_net_host_port(const smac_net_host *h) {
    return (h && h->running) ? h->port : 0;
}

int smac_net_host_poll(smac_net_host *h, int timeout_ms) {
    if (!h || !h->running || h->listen_fd == SMAC_SOCK_BAD) return -1;

#ifdef _WIN32
    WSAPOLLFD pfds[1 + SMAC_NET_MAX_PEERS];
#else
    struct pollfd pfds[1 + SMAC_NET_MAX_PEERS];
#endif
    memset(pfds, 0, sizeof pfds);

    pfds[0].fd = (smac_sys_sock)h->listen_fd;
    pfds[0].events = POLLIN;

    for (int i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
        int pidx = 1 + i;
        if (h->peers[i].fd != SMAC_SOCK_BAD) {
            pfds[pidx].fd = (smac_sys_sock)h->peers[i].fd;
            pfds[pidx].events = POLLIN | (h->peers[i].tx_len > 0 ? POLLOUT : 0);
        } else {
            pfds[pidx].fd = (smac_sys_sock)SMAC_SOCK_BAD;
            pfds[pidx].events = 0;
        }
    }

#ifdef _WIN32
    (void)WSAPoll(pfds, (ULONG)(1 + SMAC_NET_MAX_PEERS), timeout_ms < 0 ? -1 : timeout_ms);
#else
    (void)poll(pfds, (nfds_t)(1 + SMAC_NET_MAX_PEERS), timeout_ms);
#endif

    struct sockaddr_in cli_addr;
    socklen_t cli_len = sizeof cli_addr;
    smac_sys_sock cli;
    while ((cli = accept((smac_sys_sock)h->listen_fd, (struct sockaddr *)&cli_addr, &cli_len)) != (smac_sys_sock)SMAC_SOCK_BAD) {
        int free_slot = -1;
        for (int i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
            if (h->peers[i].fd == SMAC_SOCK_BAD) {
                free_slot = i;
                break;
            }
        }
        if (free_slot >= 0) {
            if (smac_net_i_nonblock(cli) == 0 && smac_net_i_nodelay(cli) == 0) {
                smac_net_i_nosigpipe(cli);
                memset(&h->peers[free_slot], 0, sizeof h->peers[free_slot]);
                h->peers[free_slot].fd = (intptr_t)cli;
            } else {
                intptr_t cfd = (intptr_t)cli;
                smac_net_i_close(&cfd);
            }
        } else {
            intptr_t cfd = (intptr_t)cli;
            smac_net_i_close(&cfd);
        }
        cli_len = sizeof cli_addr;
    }

    if (h->enable_beacon && h->udp_fd != SMAC_SOCK_BAD) {
        uint8_t beacon[44];
        memset(beacon, 0, sizeof beacon);
        memcpy(beacon, "SMACDISC", 8);
        smac_net_i_write_u16_le(beacon + 8, h->port);
        uint8_t active_count = 0;
        for (int i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
            if (h->peers[i].fd != SMAC_SOCK_BAD && h->peers[i].info.active) {
                active_count++;
            }
        }
        beacon[10] = active_count;
        beacon[11] = (uint8_t)SMAC_NET_MAX_PEERS;
        size_t hlen = strlen(h->host_name);
        if (hlen > 32) hlen = 32;
        memcpy(beacon + 12, h->host_name, hlen);

        struct sockaddr_in udp_dest;
        memset(&udp_dest, 0, sizeof udp_dest);
        udp_dest.sin_family = AF_INET;
        udp_dest.sin_port = htons(SMAC_NET_DISCOVER_PORT);
        udp_dest.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        (void)sendto((smac_sys_sock)h->udp_fd, (const char *)beacon, sizeof beacon, 0,
                     (struct sockaddr *)&udp_dest, sizeof udp_dest);
        udp_dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        (void)sendto((smac_sys_sock)h->udp_fd, (const char *)beacon, sizeof beacon, 0,
                     (struct sockaddr *)&udp_dest, sizeof udp_dest);
    }

    int total_frames = 0;
    for (int i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
        if (h->peers[i].fd == SMAC_SOCK_BAD) continue;

        int tx_ok = smac_net_i_flush_tx(h->peers[i].fd, &h->peers[i].tx_buf, &h->peers[i].tx_len);
        int eof = !smac_net_i_pump_rx(h->peers[i].fd, &h->peers[i].rx_buf, &h->peers[i].rx_len, &h->peers[i].rx_cap);

        smac_net_parsed_frame pf;
        const uint8_t *payload = NULL;
        int peek;
        int drop_me = 0;
        while ((peek = smac_net_i_peek_frame(h->peers[i].rx_buf, h->peers[i].rx_len, &pf, &payload)) > 0) {
            if (pf.msg_type == SMAC_NET_MSG_HELLO) {
                char tmp[33];
                memset(tmp, 0, sizeof tmp);
                if (pf.payload_len >= 32) {
                    memcpy(tmp, payload, 32);
                }
                snprintf(h->peers[i].info.name, sizeof h->peers[i].info.name, "%.31s",
                         tmp[0] ? tmp : "Commander");
                h->peers[i].info.faction_id = pf.payload_len >= 33 ? payload[32] : 0;
                h->peers[i].info.slot = (uint8_t)(i + 1);
                h->peers[i].info.active = 1;

                uint8_t welcome_p[33];
                memset(welcome_p, 0, sizeof welcome_p);
                welcome_p[0] = h->peers[i].info.slot;
                size_t hnamelen = strlen(h->host_name);
                if (hnamelen > 32) hnamelen = 32;
                memcpy(welcome_p + 1, h->host_name, hnamelen);
                (void)smac_net_i_append_frame(&h->peers[i].tx_buf, &h->peers[i].tx_len, &h->peers[i].tx_cap,
                                            SMAC_NET_MSG_WELCOME, h->next_seq++,
                                            h->peers[i].info.slot, h->peers[i].info.faction_id,
                                            0, 0, 0, welcome_p, 33);
                (void)smac_net_i_flush_tx(h->peers[i].fd, &h->peers[i].tx_buf, &h->peers[i].tx_len);
            } else if (pf.msg_type == SMAC_NET_MSG_READY) {
                if (h->peers[i].info.active) {
                    h->peers[i].info.ready = (pf.payload_len >= 1 && payload[0]) ? 1u : 0u;
                    host_relay_others(h, i, pf.msg_type, h->peers[i].info.slot, h->peers[i].info.faction_id, pf.flags,
                                      pf.turn, pf.world_hash, payload, pf.payload_len);
                }
            } else if (pf.msg_type == SMAC_NET_MSG_CHAT) {
                if (h->peers[i].info.active) {
                    size_t clen = pf.payload_len < 127 ? pf.payload_len : 127;
                    if (clen > 0) memcpy(h->last_chat, payload, clen);
                    h->last_chat[clen] = '\0';
                    host_relay_others(h, i, pf.msg_type, h->peers[i].info.slot, h->peers[i].info.faction_id, pf.flags,
                                      pf.turn, pf.world_hash, payload, pf.payload_len);
                }
            } else if (pf.msg_type == SMAC_NET_MSG_START_GAME) {
                if (h->peers[i].info.active) {
                    h->started = 1;
                    host_relay_others(h, i, pf.msg_type, h->peers[i].info.slot, h->peers[i].info.faction_id, pf.flags,
                                      pf.turn, pf.world_hash, payload, pf.payload_len);
                }
            } else if (pf.msg_type == SMAC_NET_MSG_TURN_SYNC) {
                if (h->peers[i].info.active) {
                    ++h->sync_count;
                    host_relay_others(h, i, pf.msg_type, h->peers[i].info.slot, h->peers[i].info.faction_id, pf.flags,
                                      pf.turn, pf.world_hash, payload, pf.payload_len);
                }
            } else if (pf.msg_type == SMAC_NET_MSG_PING) {
                (void)smac_net_i_append_frame(&h->peers[i].tx_buf, &h->peers[i].tx_len, &h->peers[i].tx_cap,
                                            SMAC_NET_MSG_PONG, h->next_seq++,
                                            h->peers[i].info.slot, h->peers[i].info.faction_id,
                                            0, 0, 0, NULL, 0);
                (void)smac_net_i_flush_tx(h->peers[i].fd, &h->peers[i].tx_buf, &h->peers[i].tx_len);
            } else if (pf.msg_type == SMAC_NET_MSG_BYE) {
                drop_me = 1;
                size_t consumed = SMAC_NET_HEADER_BYTES + pf.payload_len;
                h->peers[i].rx_len -= consumed;
                if (h->peers[i].rx_len > 0) {
                    memmove(h->peers[i].rx_buf, h->peers[i].rx_buf + consumed, h->peers[i].rx_len);
                }
                total_frames++;
                break;
            }

            size_t consumed = SMAC_NET_HEADER_BYTES + pf.payload_len;
            h->peers[i].rx_len -= consumed;
            if (h->peers[i].rx_len > 0) {
                memmove(h->peers[i].rx_buf, h->peers[i].rx_buf + consumed, h->peers[i].rx_len);
            }
            total_frames++;
        }

        if (!tx_ok || drop_me || peek < 0 || eof) {
            host_drop_peer(h, i);
        }
    }

    return total_frames;
}

int smac_net_host_broadcast_start(smac_net_host *h) {
    if (!h || !h->running) return -1;
    h->started = 1;
    host_relay_others(h, -1, SMAC_NET_MSG_START_GAME, 0, 0, 0, 0, 0, NULL, 0);
    return 0;
}

int smac_net_host_broadcast_turn(smac_net_host *h, const smac_world *w) {
    if (!h || !h->running || !w) return -1;
    uint8_t *buf = NULL;
    size_t len = 0;
    if (smac_world_save_native(w, &buf, &len) != 0) return -1;
    if (len > (size_t)SMAC_NET_MAX_PAYLOAD) {
        free(buf);
        return -1;
    }

    uint64_t hash = smac_world_hash(w);
    host_relay_others(h, -1, SMAC_NET_MSG_TURN_SYNC, 0, 0, 0, w->turn, hash, buf, (uint32_t)len);
    free(buf);
    ++h->sync_count;
    return 0;
}

int smac_net_host_broadcast_chat(smac_net_host *h, const char *msg) {
    if (!h || !h->running || !msg) return -1;
    size_t len = strlen(msg);
    if (len > 127) len = 127;
    snprintf(h->last_chat, sizeof h->last_chat, "%.*s", (int)len, msg);
    host_relay_others(h, -1, SMAC_NET_MSG_CHAT, 0, 0, 0, 0, 0,
                      (const uint8_t *)msg, (uint32_t)len);
    return 0;
}

void smac_net_host_stop(smac_net_host *h) {
    if (!h) return;
    if (h->running) {
        smac_net_i_close(&h->listen_fd);
        smac_net_i_close(&h->udp_fd);
    }
    for (size_t i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
        if (h->peers[i].fd != SMAC_SOCK_BAD || h->peers[i].rx_buf || h->peers[i].tx_buf) {
            host_drop_peer(h, i);
        }
    }
    if (h->running) {
        smac_net_shutdown();
    }
    memset(h, 0, sizeof *h);
    h->listen_fd = SMAC_SOCK_BAD;
    h->udp_fd = SMAC_SOCK_BAD;
    for (size_t i = 0; i < SMAC_NET_MAX_PEERS; ++i) {
        h->peers[i].fd = SMAC_SOCK_BAD;
    }
}
