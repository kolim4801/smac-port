/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "net/net_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
static int g_wsa_init_count = 0;
#endif

int smac_net_init(void) {
#ifdef _WIN32
    if (g_wsa_init_count == 0) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return -1;
        }
    }
    g_wsa_init_count++;
    return 0;
#else
    return 0;
#endif
}

void smac_net_shutdown(void) {
#ifdef _WIN32
    if (g_wsa_init_count > 0) {
        g_wsa_init_count--;
        if (g_wsa_init_count == 0) {
            WSACleanup();
        }
    }
#endif
}

int smac_net_i_nonblock(smac_sys_sock s) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(s, FIONBIO, &mode) == 0 ? 0 : -1;
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0 ? 0 : -1;
#endif
}

int smac_net_i_nodelay(smac_sys_sock s) {
    int flag = 1;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&flag, sizeof(flag)) == 0 ? 0 : -1;
}

void smac_net_i_nosigpipe(smac_sys_sock s) {
#ifdef __APPLE__
    int flag = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &flag, sizeof(flag));
#else
    (void)s;
#endif
}

void smac_net_i_close(intptr_t *pfd) {
    if (!pfd || *pfd == SMAC_SOCK_BAD) return;
#ifdef _WIN32
    closesocket((SOCKET)*pfd);
#else
    close((int)*pfd);
#endif
    *pfd = SMAC_SOCK_BAD;
}

int smac_net_i_wouldblock(void) {
#ifdef _WIN32
    int err = WSAGetLastError();
    return (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
    return (errno == EAGAIN ||
#if defined(EWOULDBLOCK) && EWOULDBLOCK != EAGAIN
            errno == EWOULDBLOCK ||
#endif
            errno == EINPROGRESS);
#endif
}

int smac_net_i_poll1(intptr_t fd, int want_read, int want_write, int timeout_ms, int *out_can_read, int *out_can_write, int *out_err) {
    if (out_can_read) *out_can_read = 0;
    if (out_can_write) *out_can_write = 0;
    if (out_err) *out_err = 0;

    if (fd == SMAC_SOCK_BAD) {
        if (out_err) *out_err = 1;
        return -1;
    }

#ifdef _WIN32
    WSAPOLLFD pfd;
    pfd.fd = (SOCKET)fd;
    pfd.events = 0;
    if (want_read) pfd.events |= POLLIN;
    if (want_write) pfd.events |= POLLOUT;
    pfd.revents = 0;

    int r = WSAPoll(&pfd, 1, timeout_ms);
    if (r < 0) {
        if (out_err) *out_err = 1;
        return -1;
    }
    if (r == 0) return 0;

    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        if (out_err) *out_err = 1;
    }
    if (pfd.revents & POLLIN) {
        if (out_can_read) *out_can_read = 1;
    }
    if (pfd.revents & POLLOUT) {
        if (out_can_write) *out_can_write = 1;
    }
    return 1;
#else
    struct pollfd pfd;
    pfd.fd = (int)fd;
    pfd.events = 0;
    if (want_read) pfd.events |= POLLIN;
    if (want_write) pfd.events |= POLLOUT;
    pfd.revents = 0;

    int r = poll(&pfd, 1, timeout_ms);
    if (r < 0 && errno == EINTR) return 0;
    if (r < 0) {
        if (out_err) *out_err = 1;
        return -1;
    }
    if (r == 0) return 0;

    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        if (out_err) *out_err = 1;
    }
    if (pfd.revents & POLLIN) {
        if (out_can_read) *out_can_read = 1;
    }
    if (pfd.revents & POLLOUT) {
        if (out_can_write) *out_can_write = 1;
    }
    return 1;
#endif
}

void smac_net_i_write_u16_le(uint8_t *b, uint16_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
}

uint16_t smac_net_i_read_u16_le(const uint8_t *b) {
    return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static void write_u32_le(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint32_t read_u32_le(const uint8_t *b) {
    return (uint32_t)b[0] |
           ((uint32_t)b[1] << 8) |
           ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static void write_u64_le(uint8_t *b, uint64_t v) {
    b[0] = (uint8_t)(v & 0xFF);
    b[1] = (uint8_t)((v >> 8) & 0xFF);
    b[2] = (uint8_t)((v >> 16) & 0xFF);
    b[3] = (uint8_t)((v >> 24) & 0xFF);
    b[4] = (uint8_t)((v >> 32) & 0xFF);
    b[5] = (uint8_t)((v >> 40) & 0xFF);
    b[6] = (uint8_t)((v >> 48) & 0xFF);
    b[7] = (uint8_t)((v >> 56) & 0xFF);
}

static uint64_t read_u64_le(const uint8_t *b) {
    return (uint64_t)b[0] |
           ((uint64_t)b[1] << 8) |
           ((uint64_t)b[2] << 16) |
           ((uint64_t)b[3] << 24) |
           ((uint64_t)b[4] << 32) |
           ((uint64_t)b[5] << 40) |
           ((uint64_t)b[6] << 48) |
           ((uint64_t)b[7] << 56);
}

int smac_net_i_append_frame(uint8_t **buf, size_t *len, size_t *cap,
                           uint16_t type, uint32_t seq, uint8_t slot, uint8_t fid,
                           uint16_t flags, uint32_t turn, uint64_t hash,
                           const uint8_t *payload, uint32_t plen) {
    if (!buf || !len || !cap) return -1;
    if (plen > (uint32_t)SMAC_NET_MAX_PAYLOAD) return -1;
    if (plen > 0 && !payload) return -1;

    size_t frame_total = 44 + (size_t)plen;
    if (*len > SIZE_MAX - frame_total) return -1;
    size_t needed = *len + frame_total;

    if (needed > *cap) {
        size_t new_cap = *cap == 0 ? 1024 : *cap;
        while (new_cap < needed) {
            if (new_cap > SIZE_MAX / 2) {
                new_cap = needed;
                break;
            }
            new_cap *= 2;
        }
        uint8_t *nbuf = realloc(*buf, new_cap);
        if (!nbuf) return -1;
        *buf = nbuf;
        *cap = new_cap;
    }

    uint8_t *hdr = *buf + *len;
    hdr[0] = 'S'; hdr[1] = 'M'; hdr[2] = 'M'; hdr[3] = '1';
    smac_net_i_write_u16_le(hdr + 4, (uint16_t)SMAC_NET_PROTO_VER);
    smac_net_i_write_u16_le(hdr + 6, type);
    write_u32_le(hdr + 8, seq);
    hdr[12] = slot;
    hdr[13] = fid;
    smac_net_i_write_u16_le(hdr + 14, flags);
    write_u32_le(hdr + 16, turn);
    write_u64_le(hdr + 20, hash);
    write_u32_le(hdr + 28, plen);

    if (plen > 0) {
        uint8_t digest[32];
        smac_sha256_buf(payload, plen, digest);
        memcpy(hdr + 32, digest, 12);
        memcpy(*buf + *len + 44, payload, plen);
    } else {
        memset(hdr + 32, 0, 12);
    }

    *len = needed;
    return 0;
}

int smac_net_i_flush_tx(intptr_t fd, uint8_t **buf, size_t *len) {
    if (!buf || !len) return 0;
    if (*len == 0) return 1;
    if (fd == SMAC_SOCK_BAD) return 0;

    int send_flags = 0;
#ifdef MSG_NOSIGNAL
    send_flags = MSG_NOSIGNAL;
#endif

    while (*len > 0) {
        size_t chunk_size = *len > 65536 ? 65536 : *len;
        ssize_t sent = send((smac_sys_sock)fd, (const char *)*buf, (int)chunk_size, send_flags);
        if (sent < 0) {
            if (smac_net_i_wouldblock()) {
                return 1;
            }
            return 0;
        }
        if (sent == 0) {
            return 0;
        }
        size_t s = (size_t)sent;
        *len -= s;
        if (*len > 0) {
            memmove(*buf, *buf + s, *len);
        }
    }
    return 1;
}

int smac_net_i_pump_rx(intptr_t fd, uint8_t **buf, size_t *len, size_t *cap) {
    if (!buf || !len || !cap) return 0;
    if (fd == SMAC_SOCK_BAD) return 0;

    const size_t max_rx_cap = (size_t)SMAC_NET_HEADER_BYTES + (size_t)SMAC_NET_MAX_PAYLOAD + 4096u;
    const size_t max_per_call = 256u * 1024u;
    size_t total_recvd = 0;

    uint8_t tmp[4096];
    for (;;) {
        ssize_t recvd = recv((smac_sys_sock)fd, (char *)tmp, sizeof(tmp), 0);
        if (recvd < 0) {
            if (smac_net_i_wouldblock()) {
                return 1;
            }
            return 0;
        }
        if (recvd == 0) {
            return 0;
        }

        size_t r = (size_t)recvd;
        if (*len > SIZE_MAX - r || *len + r > max_rx_cap) return 0;
        size_t needed = *len + r;

        if (needed > *cap) {
            size_t new_cap = *cap == 0 ? 4096 : *cap;
            while (new_cap < needed) {
                if (new_cap > SIZE_MAX / 2) {
                    new_cap = needed;
                    break;
                }
                new_cap *= 2;
            }
            uint8_t *nbuf = realloc(*buf, new_cap);
            if (!nbuf) return 0;
            *buf = nbuf;
            *cap = new_cap;
        }

        memcpy(*buf + *len, tmp, r);
        *len = needed;
        total_recvd += r;
        if (total_recvd >= max_per_call) return 1;
    }
}

int smac_net_i_peek_frame(const uint8_t *buf, size_t len, smac_net_parsed_frame *out, const uint8_t **payload_out) {
    if (len < 44) return 0;
    if (!buf) return -1;

    if (memcmp(buf, "SMM1", 4) != 0) return -1;

    uint16_t ver = smac_net_i_read_u16_le(buf + 4);
    if (ver != (uint16_t)SMAC_NET_PROTO_VER) return -1;

    uint32_t plen = read_u32_le(buf + 28);
    if (plen > (uint32_t)SMAC_NET_MAX_PAYLOAD) return -1;

    if (len < 44 + (size_t)plen) return 0;

    if (plen > 0) {
        uint8_t digest[32];
        smac_sha256_buf(buf + 44, plen, digest);
        int diff = 0;
        for (int i = 0; i < 12; i++) {
            diff |= (buf[32 + i] ^ digest[i]);
        }
        if (diff != 0) return -1;
    } else {
        int diff = 0;
        for (int i = 0; i < 12; i++) {
            diff |= buf[32 + i];
        }
        if (diff != 0) return -1;
    }

    if (out) {
        out->msg_type = smac_net_i_read_u16_le(buf + 6);
        out->seq = read_u32_le(buf + 8);
        out->slot = buf[12];
        out->fid = buf[13];
        out->flags = smac_net_i_read_u16_le(buf + 14);
        out->turn = read_u32_le(buf + 16);
        out->world_hash = read_u64_le(buf + 20);
        out->payload_len = plen;
    }

    if (payload_out) {
        *payload_out = buf + 44;
    }

    return 1;
}
