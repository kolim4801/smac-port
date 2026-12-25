/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_MATCHMAKER_H
#define SMAC_MATCHMAKER_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_MATCHMAKER_DEFAULT_PORT = 7746,
    SMAC_MATCHMAKER_MAX_ROOMS = 32,
    SMAC_MATCHMAKER_MAX_ROOMS_PER_HOST = 4,
    SMAC_MATCHMAKER_MAX_CLIENTS = 16,
    SMAC_MATCHMAKER_MAX_CLIENTS_PER_HOST = 4,
    SMAC_MATCHMAKER_LINE_MAX = 256,
    SMAC_MATCHMAKER_LINE_TIMEOUT_SEC = 10,
    SMAC_MATCHMAKER_TTL_SEC = 90,
    SMAC_MATCHMAKER_NAME_MAX = 48,
    SMAC_MATCHMAKER_TOKEN_LEN = 16,
    SMAC_MATCHMAKER_TX_MAX = 5120
};

typedef struct smac_mm_room {
    uint32_t id;
    char host[64];
    uint16_t port;
    uint8_t cur_players;
    uint8_t max_players;
    char ruleset[16];
    char name[SMAC_MATCHMAKER_NAME_MAX];
    char token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
    int64_t last_seen_sec;
    uint8_t active;
} smac_mm_room;

typedef struct smac_mm_client {
    intptr_t fd;
    char host[64];
    char rx[SMAC_MATCHMAKER_LINE_MAX + 1];
    size_t rx_len;
    uint8_t drop_line;
    char tx[SMAC_MATCHMAKER_TX_MAX];
    size_t tx_pos, tx_len;
    uint8_t close_after_tx;
    int64_t last_activity_sec;
    int64_t line_start_sec;
    uint8_t active;
} smac_mm_client;

typedef struct smac_matchmaker {
    intptr_t listen_fd;
    uint16_t port;
    uint32_t next_id;
    int64_t ttl_sec;
    uint8_t max_rooms_per_host;
    smac_mm_room rooms[SMAC_MATCHMAKER_MAX_ROOMS];
    smac_mm_client clients[SMAC_MATCHMAKER_MAX_CLIENTS];
    uint8_t running;
} smac_matchmaker;

/* The TCP line protocol is plaintext; use a trusted LAN/VPN or a TLS reverse proxy.
 * Int-returning functions return 0 on success and -1 on failure. */
int smac_matchmaker_start(smac_matchmaker *mm, uint16_t port);
uint16_t smac_matchmaker_port(const smac_matchmaker *mm);
void smac_matchmaker_expire(smac_matchmaker *mm, int64_t now_sec);
int smac_matchmaker_poll(smac_matchmaker *mm, int timeout_ms);
void smac_matchmaker_stop(smac_matchmaker *mm);

/* Resolve a host to a numeric IPv4 address in a 64-byte buffer. */
int smac_matchmaker_resolve_ipv4(const char *host, char out_ip[64]);

/* out_token must have space for SMAC_MATCHMAKER_TOKEN_LEN plus the terminator. */
int smac_matchmaker_register(const char *lobby_host, uint16_t lobby_port,
                             uint16_t game_port, uint8_t cur_players,
                             uint8_t max_players, const char *ruleset,
                             const char *name, uint32_t *out_room_id,
                             char *out_token, size_t out_token_sz);
int smac_matchmaker_heartbeat(const char *lobby_host, uint16_t lobby_port,
                              uint32_t room_id, const char *token, uint8_t cur_players);
int smac_matchmaker_unregister(const char *lobby_host, uint16_t lobby_port,
                               uint32_t room_id, const char *token);

/* out_count receives the number copied. Listed rooms have an empty token and
 * last_seen_sec set to 0. */
int smac_matchmaker_list(const char *lobby_host, uint16_t lobby_port,
                         smac_mm_room *out_rooms, size_t max_rooms,
                         size_t *out_count);

#endif
