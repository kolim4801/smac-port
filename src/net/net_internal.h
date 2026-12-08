/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_NET_INTERNAL_H
#define SMAC_NET_INTERNAL_H

#include "net/net_mp.h"
#include "core/sha256.h"

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET smac_sys_sock;
#define SMAC_SOCK_BAD ((intptr_t)INVALID_SOCKET)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int smac_sys_sock;
#define SMAC_SOCK_BAD ((intptr_t)-1)
#endif

typedef struct smac_net_parsed_frame {
    uint16_t msg_type, flags;
    uint32_t seq, turn, payload_len;
    uint8_t slot, fid;
    uint64_t world_hash;
} smac_net_parsed_frame;

int smac_net_i_nonblock(smac_sys_sock s);
int smac_net_i_nodelay(smac_sys_sock s);
void smac_net_i_nosigpipe(smac_sys_sock s);
void smac_net_i_close(intptr_t *pfd);
int smac_net_i_wouldblock(void);
int smac_net_i_poll1(intptr_t fd, int want_read, int want_write, int timeout_ms, int *out_can_read, int *out_can_write, int *out_err);
void smac_net_i_write_u16_le(uint8_t *b, uint16_t v);
uint16_t smac_net_i_read_u16_le(const uint8_t *b);
int smac_net_i_append_frame(uint8_t **buf, size_t *len, size_t *cap, uint16_t type, uint32_t seq, uint8_t slot, uint8_t fid, uint16_t flags, uint32_t turn, uint64_t hash, const uint8_t *payload, uint32_t plen);
int smac_net_i_flush_tx(intptr_t fd, uint8_t **buf, size_t *len);
int smac_net_i_pump_rx(intptr_t fd, uint8_t **buf, size_t *len, size_t *cap);
int smac_net_i_peek_frame(const uint8_t *buf, size_t len, smac_net_parsed_frame *out, const uint8_t **payload_out);

#endif
