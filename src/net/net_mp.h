/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_NET_MP_H
#define SMAC_NET_MP_H

#include "core/sha256.h"
#include "rules/rules.h"
#include "sim/world.h"

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_NET_DEFAULT_PORT = 7744,
    SMAC_NET_DISCOVER_PORT = 7745,
    SMAC_NET_HEADER_BYTES = 44,
    SMAC_NET_PROTO_VER = 1,
    SMAC_NET_MAX_PEERS = 7,
    SMAC_NET_MAX_PAYLOAD = SMAC_SIM_MAX_NATIVE_BYTES
};

typedef enum smac_net_msg_type {
    SMAC_NET_MSG_HELLO = 1,
    SMAC_NET_MSG_WELCOME = 2,
    SMAC_NET_MSG_READY = 3,
    SMAC_NET_MSG_START_GAME = 4,
    SMAC_NET_MSG_TURN_SYNC = 5,
    SMAC_NET_MSG_CHAT = 6,
    SMAC_NET_MSG_PING = 7,
    SMAC_NET_MSG_PONG = 8,
    SMAC_NET_MSG_BYE = 9
} smac_net_msg_type;

typedef struct smac_net_peer_info {
    uint8_t active;
    uint8_t slot;
    uint8_t faction_id;
    uint8_t ready;
    char name[32];
} smac_net_peer_info;

typedef struct smac_net_discover_entry {
    uint8_t valid;
    char host[64];
    uint16_t port;
    uint8_t peer_count;
    uint8_t max_peers;
    char session_name[32];
} smac_net_discover_entry;

typedef struct smac_net_peer {
    intptr_t fd;
    smac_net_peer_info info;
    uint8_t *rx_buf;
    size_t rx_len;
    size_t rx_cap;
    uint8_t *tx_buf;
    size_t tx_len;
    size_t tx_cap;
    uint32_t seq_in;
} smac_net_peer;

typedef struct smac_net_host {
    intptr_t listen_fd;
    intptr_t udp_fd;
    uint16_t port;
    uint8_t running;
    uint8_t started;
    uint8_t enable_beacon;
    uint8_t desync_detected;
    char host_name[32];
    uint32_t next_seq;
    uint32_t sync_count;
    char last_chat[128];
    smac_net_peer peers[SMAC_NET_MAX_PEERS];
} smac_net_host;

typedef struct smac_net_client {
    intptr_t fd;
    uint8_t connected;
    uint8_t connecting;
    uint8_t ready;
    uint8_t started;
    uint8_t slot;
    uint8_t faction_id;
    uint8_t desync_detected;
    char player_name[32];
    uint32_t next_seq;
    uint32_t sync_count;
    char last_chat[128];
    uint8_t *rx_buf;
    size_t rx_len;
    size_t rx_cap;
    uint8_t *tx_buf;
    size_t tx_len;
    size_t tx_cap;
} smac_net_client;

typedef struct smac_net_discover {
    intptr_t udp_fd;
    uint8_t active;
    smac_net_discover_entry entries[16];
    size_t count;
} smac_net_discover;

int smac_net_init(void);
void smac_net_shutdown(void);

int smac_net_host_start(smac_net_host *h, uint16_t port, const char *host_name, int enable_beacon);
uint16_t smac_net_host_port(const smac_net_host *h);
int smac_net_host_poll(smac_net_host *h, int timeout_ms);
int smac_net_host_broadcast_start(smac_net_host *h);
int smac_net_host_broadcast_turn(smac_net_host *h, const smac_world *w);
int smac_net_host_broadcast_chat(smac_net_host *h, const char *msg);
void smac_net_host_stop(smac_net_host *h);

int smac_net_client_connect(smac_net_client *c, const char *host, uint16_t port,
                            const char *player_name, uint8_t faction_id);
int smac_net_client_poll(smac_net_client *c, const smac_rules *rules_opt,
                         smac_world *world_opt, int timeout_ms);
int smac_net_client_send_ready(smac_net_client *c, int ready);
int smac_net_client_send_chat(smac_net_client *c, const char *msg);
int smac_net_client_send_turn(smac_net_client *c, const smac_world *w);
int smac_net_client_send_raw_turn(smac_net_client *c, uint32_t turn,
                                  uint64_t claimed_world_hash,
                                  const uint8_t *payload, uint32_t payload_len);
void smac_net_client_disconnect(smac_net_client *c);

int smac_net_discover_start(smac_net_discover *d);
int smac_net_discover_poll(smac_net_discover *d, int timeout_ms);
void smac_net_discover_stop(smac_net_discover *d);

#endif
