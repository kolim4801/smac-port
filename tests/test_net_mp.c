/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "net/matchmaker.h"
#include "net/net_internal.h"
#include "net/net_mp.h"
#include "sim/world.h"
#include "sim/internal.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static smac_rule_row rows[70] = {
    [0]={1,{1},{3}}, [1]={1,{1},{2}}, [2]={2,{3,2},{3,2}}, [5]={1,{1},{100}}, [6]={1,{1},{2}}, [7]={1,{1},{10}}, [12]={1,{1},{4}}, [13]={1,{1},{8}}, [17]={2,{1,1},{3,2}}, [21]={1,{1},{25}}, [59]={1,{1},{1}}, [61]={1,{1},{1}}, [69]={1,{1},{1}}
};
static smac_resource_info resources[9] = {
    [0]={"Water",1,0,0,0}, [1]={"Center",3,2,3,0}, [2]={"Flat",1,1,1,0}, [3]={"Moist",2,1,1,0}
};
static smac_chassis chassis[] = {
    {.name="Foot",.speed=1,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Speeder",.speed=2,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Hull",.speed=2,.triad=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Jet",.speed=4,.triad=2,.range=2,.preq_idx=SMAC_PREQ_NONE}
};
static smac_reactor reactors[] = {
    {.name="Fission",.power=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Fusion",.power=2,.preq_idx=5}
};
static smac_weapon weapons[] = {
    {.name="Tool",.preq_idx=SMAC_PREQ_NONE},
    {.name="Hand",.offense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Laser",.offense=2,.preq_idx=SMAC_PREQ_NONE},
    {.name="Particle",.offense=4,.preq_idx=5},
    {.name="Probe Team",.mode=11,.preq_idx=SMAC_PREQ_NONE},
    {.name="Transport",.mode=7,.preq_idx=SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {
    {.name="Scout",.defense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Synth",.defense=3,.preq_idx=6}
};
static smac_unit_proto units[7] = {
    {.name="Settler", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=8, .cost=4, .preq_idx=SMAC_PREQ_NONE},
    {.name="Former", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=9, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Scout", .chassis_name="Foot", .weapon_name="Hand", .defense_name="Scout", .plan=0, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Rover", .chassis_name="Speeder", .weapon_name="Laser", .defense_name="Scout", .plan=0, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Probe", .chassis_name="Speeder", .weapon_name="Probe Team", .defense_name="Scout", .plan=11, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Transport", .chassis_name="Hull", .weapon_name="Transport", .defense_name="Scout", .plan=7, .carry=2, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Jet", .chassis_name="Jet", .weapon_name="Laser", .defense_name="Scout", .plan=4, .cost=4, .preq_idx=SMAC_PREQ_NONE}
};
static smac_facility facilities[8] = {
    {.name="Headquarters", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recreation Commons", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recycling Tanks", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Perimeter Defense", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Network Node", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Children's Creche", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Stockpile Energy", .cost=0, .preq_idx=SMAC_PREQ_NONE},
    {.name="Telepathic Matrix", .is_project=1, .cost=100, .preq_idx=SMAC_PREQ_NONE}
};
static smac_citizen citizens[2] = {
    {.singular="Worker", .is_specialist=0, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1},
    {.singular="Doctor", .is_specialist=1, .psych=2, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1}
};
static smac_terrain_order terrain[12] = {
    [0]={"Farm", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [2]={"Mine", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [3]={"Solar Collector", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [4]={"Forest", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [5]={"Road", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE},
    [6]={"Sensor", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE}
};
static smac_tech techs[7] = {
    [0] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [1] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [2] = {.flags=0x10, .preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [3] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [4] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [5] = {.preq1_idx=0, .preq2_idx=SMAC_PREQ_NONE}, [6] = {.preq1_idx=2, .preq2_idx=SMAC_PREQ_NONE}
};
static smac_faction factions[7] = {
    {.file_stem = "FAC1", .ai = {1, 1, 0, 0, 0}, .favored = {.category = "Politics", .model = "Police State"},
     .aversion = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC2", .ai = {-1, 0, 1, 0, 0}, .favored = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC3", .ai = {0, 0, 0, 1, 1}},
    {.file_stem = "FAC4", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC5", .ai = {0, 1, 1, 1, 1}},
    {.file_stem = "FAC6", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC7", .ai = {0, 1, 1, 1, 1}}
};
static smac_rules rules;
static smac_socio_model models[SMAC_RULES_SOCIO_MODELS];

static smac_map make_map(void) {
    static smac_map_tile tiles[48*48/2];
    for(size_t i=0; i<48*48/2; ++i) tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x=48, .axis_y=48, .tiles=tiles, .tile_count=48*48/2};
}

static void place(smac_world *w, size_t index, int16_t x, int16_t y) {
    int16_t old_x = w->units[index].x, old_y = w->units[index].y;
    w->units[index].x = x; w->units[index].y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static void setup(smac_world *w, uint64_t seed) {
    smac_world_free(w); *w = (smac_world){0};
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = (int32_t)(i / 4);
        models[i].slot_idx = (int32_t)(i % 4);
        models[i].preq_idx = (i == 1 || i == 2) ? 4 : SMAC_PREQ_NONE;
    }
    for (size_t i = 0; i < COUNT(terrain); ++i)
        if (!terrain[i].name[0])
            terrain[i].preq_idx = terrain[i].sea_preq_idx = SMAC_PREQ_DISABLE;

    rules = (smac_rules){
        .rules = rows, .rule_count = COUNT(rows),
        .resources = resources, .resource_count = COUNT(resources),
        .chassis = chassis, .chassis_count = COUNT(chassis),
        .reactors = reactors, .reactor_count = COUNT(reactors),
        .weapons = weapons, .weapon_count = COUNT(weapons),
        .defenses = defenses, .defense_count = COUNT(defenses),
        .units = units, .unit_count = COUNT(units),
        .facilities = facilities, .facility_count = COUNT(facilities),
        .citizens = citizens, .citizen_count = COUNT(citizens),
        .terrain = terrain, .terrain_count = COUNT(terrain),
        .factions = factions, .faction_count = COUNT(factions),
        .techs = techs, .tech_count = COUNT(techs),
        .socio_models = models, .socio_model_count = COUNT(models)
    };
    smac_map map = make_map();
    CHECK(smac_world_init_from_map(w, &rules, &map, seed, 0) == 0);
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void poll_loop(smac_net_host *host, smac_net_client *c1, smac_net_client *c2, int (*cond)(const smac_net_host*, const smac_net_client*, const smac_net_client*)) {
    for (int iter = 0; iter < 200; ++iter) {
        if (cond(host, c1, c2)) return;
        smac_net_host_poll(host, 5);
        smac_net_client_poll(c1, &rules, NULL, 5);
        smac_net_client_poll(c2, &rules, NULL, 5);
    }
    CHECK(cond(host, c1, c2));
}

static void poll_loop_world(smac_net_host *host, smac_net_client *c1, smac_net_client *c2, smac_world *w1, smac_world *w2, int (*cond)(const smac_net_host*, const smac_net_client*, const smac_net_client*)) {
    for (int iter = 0; iter < 200; ++iter) {
        if (cond(host, c1, c2)) return;
        smac_net_host_poll(host, 5);
        smac_net_client_poll(c1, &rules, w1, 5);
        smac_net_client_poll(c2, &rules, w2, 5);
    }
    CHECK(cond(host, c1, c2));
}

static int cond_connected(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)h;
    return c1->connected && c1->slot >= 1 && c2->connected && c2->slot >= 1 && c1->slot != c2->slot;
}

static int cond_started(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)h;
    return c1->started && c2->started;
}

static int cond_chat(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)c1;
    return strcmp(c2->last_chat, "Pact proposed") == 0 && strcmp(h->last_chat, "Pact proposed") == 0;
}

static int cond_sync1(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)h;
    return c1->sync_count >= 1 && c2->sync_count >= 1;
}

static int cond_sync2(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)h; (void)c1;
    return c2->sync_count >= 2;
}

static int cond_desync(const smac_net_host *h, const smac_net_client *c1, const smac_net_client *c2) {
    (void)h; (void)c1;
    return c2->desync_detected == 1;
}

static void test_host_two_clients_turn_sync_and_desync(void) {
    smac_world host_world = {0}, c1_world = {0}, c2_world = {0};
    setup(&host_world, 55);
    setup(&c1_world, 99);
    setup(&c2_world, 99);
    CHECK(smac_world_hash(&host_world) != smac_world_hash(&c2_world));

    smac_net_host host = {0};
    CHECK(smac_net_host_start(&host, 0, "ChironHost", 0) == 0);
    uint16_t port = smac_net_host_port(&host);
    CHECK(port != 0);

    smac_net_client c1 = {0}, c2 = {0};
    CHECK(smac_net_client_connect(&c1, "127.0.0.1", port, "Lal", 1) == 0);
    CHECK(smac_net_client_connect(&c2, "127.0.0.1", port, "Yang", 2) == 0);

    poll_loop(&host, &c1, &c2, cond_connected);

    CHECK(smac_net_client_send_ready(&c1, 1) == 0);
    CHECK(smac_net_host_broadcast_start(&host) == 0);

    poll_loop(&host, &c1, &c2, cond_started);

    CHECK(smac_net_client_send_chat(&c1, "Pact proposed") == 0);

    poll_loop(&host, &c1, &c2, cond_chat);

    smac_world_end_turn(&host_world);
    uint64_t expected_hash = smac_world_hash(&host_world);
    CHECK(expected_hash != smac_world_hash(&c2_world));

    CHECK(smac_net_host_broadcast_turn(&host, &host_world) == 0);

    poll_loop_world(&host, &c1, &c2, &c1_world, &c2_world, cond_sync1);

    CHECK(smac_world_hash(&c1_world) == expected_hash);
    CHECK(smac_world_hash(&c2_world) == expected_hash);

    smac_world_end_turn(&c1_world);
    uint64_t c1_turn2_hash = smac_world_hash(&c1_world);
    CHECK(smac_net_client_send_turn(&c1, &c1_world) == 0);

    poll_loop_world(&host, &c1, &c2, &c1_world, &c2_world, cond_sync2);

    CHECK(smac_world_hash(&c2_world) == c1_turn2_hash);

    uint8_t *raw_buf = NULL;
    size_t raw_len = 0;
    CHECK(smac_world_save_native(&host_world, &raw_buf, &raw_len) == 0);

    CHECK(smac_net_client_send_raw_turn(&c1, host_world.turn, smac_world_hash(&host_world) ^ 0x12345678ULL, raw_buf, (uint32_t)raw_len) == 0);
    free(raw_buf);

    poll_loop_world(&host, &c1, &c2, &c1_world, &c2_world, cond_desync);

    CHECK(smac_world_hash(&c2_world) == c1_turn2_hash);

    smac_net_client_disconnect(&c1);
    smac_net_client_disconnect(&c2);

    for (int i = 0; i < 10; ++i) {
        smac_net_host_poll(&host, 5);
    }

    smac_net_host_stop(&host);

    smac_world_free(&host_world);
    smac_world_free(&c1_world);
    smac_world_free(&c2_world);
}

static uint16_t get_closed_port(void) {
    smac_sys_sock s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == (smac_sys_sock)SMAC_SOCK_BAD) return 59999;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = 0;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0) {
        intptr_t cfd = (intptr_t)s;
        smac_net_i_close(&cfd);
        return 59999;
    }
    socklen_t len = sizeof addr;
    if (getsockname(s, (struct sockaddr *)&addr, &len) != 0) {
        intptr_t cfd = (intptr_t)s;
        smac_net_i_close(&cfd);
        return 59999;
    }
    uint16_t port = ntohs(addr.sin_port);
    intptr_t cfd = (intptr_t)s;
    smac_net_i_close(&cfd);
    return port;
}

static void test_unused_refused_port_connect_cleanup(void) {
    uint16_t port = get_closed_port();
    smac_net_client c = {0};
    int res = smac_net_client_connect(&c, "127.0.0.1", port, "Tester", 1);
    if (res == 0) {
        for (int i = 0; i < 10; ++i) {
            smac_net_client_poll(&c, NULL, NULL, 5);
        }
    }
    smac_net_client_disconnect(&c);
    CHECK(c.fd == SMAC_SOCK_BAD);
    CHECK(!c.connected);
    CHECK(!c.connecting);
}

static void test_unauthenticated_pre_hello_frames_ignored(void) {
    smac_net_host host = {0};
    CHECK(smac_net_host_start(&host, 0, "TestHost", 0) == 0);
    uint16_t port = smac_net_host_port(&host);
    CHECK(port != 0);

    smac_net_client auth_c = {0};
    CHECK(smac_net_client_connect(&auth_c, "127.0.0.1", port, "AuthUser", 1) == 0);

    for (int i = 0; i < 50; ++i) {
        if (auth_c.connected && auth_c.slot >= 1) break;
        smac_net_host_poll(&host, 5);
        smac_net_client_poll(&auth_c, NULL, NULL, 5);
    }
    CHECK(auth_c.connected);

    smac_sys_sock raw_s = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(raw_s != (smac_sys_sock)SMAC_SOCK_BAD);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(raw_s, (struct sockaddr *)&addr, sizeof addr) == 0);

    uint8_t *tx = NULL;
    size_t tx_len = 0, tx_cap = 0;
    const char *bad_chat = "UnauthPreHelloChat";
    CHECK(smac_net_i_append_frame(&tx, &tx_len, &tx_cap, SMAC_NET_MSG_CHAT, 1, 0, 0, 0, 0, 0,
                                  (const uint8_t *)bad_chat, (uint32_t)strlen(bad_chat)) == 0);
    CHECK(smac_net_i_append_frame(&tx, &tx_len, &tx_cap, SMAC_NET_MSG_TURN_SYNC, 2, 0, 0, 0, 1,
                                  0xDEADBEEFULL, NULL, 0) == 0);
    CHECK(send(raw_s, (const char *)tx, (int)tx_len, 0) == (ssize_t)tx_len);
    free(tx);

    for (int i = 0; i < 20; ++i) {
        smac_net_host_poll(&host, 5);
        smac_net_client_poll(&auth_c, NULL, NULL, 5);
    }

    CHECK(strcmp(host.last_chat, bad_chat) != 0);
    CHECK(strcmp(auth_c.last_chat, bad_chat) != 0);
    CHECK(host.running);

    intptr_t raw_fd = (intptr_t)raw_s;
    smac_net_i_close(&raw_fd);

    smac_net_client_disconnect(&auth_c);
    smac_net_host_stop(&host);
}

static void test_bye_followed_by_welcome_in_same_stream(void) {
    smac_sys_sock listen_s = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listen_s != (smac_sys_sock)SMAC_SOCK_BAD);

    int reuse = 1;
    setsockopt(listen_s, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof reuse);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = 0;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(listen_s, (struct sockaddr *)&addr, sizeof addr) == 0);
    CHECK(listen(listen_s, 1) == 0);

    socklen_t alen = sizeof addr;
    CHECK(getsockname(listen_s, (struct sockaddr *)&addr, &alen) == 0);
    uint16_t lport = ntohs(addr.sin_port);

    smac_net_client c = {0};
    CHECK(smac_net_client_connect(&c, "127.0.0.1", lport, "TestClient", 1) == 0);

    smac_sys_sock conn_s = accept(listen_s, NULL, NULL);
    CHECK(conn_s != (smac_sys_sock)SMAC_SOCK_BAD);

    uint8_t *tx = NULL;
    size_t tx_len = 0, tx_cap = 0;
    CHECK(smac_net_i_append_frame(&tx, &tx_len, &tx_cap, SMAC_NET_MSG_BYE, 1, 0, 0, 0, 0, 0, NULL, 0) == 0);
    uint8_t welcome_p[33];
    memset(welcome_p, 0, sizeof welcome_p);
    welcome_p[0] = 1;
    CHECK(smac_net_i_append_frame(&tx, &tx_len, &tx_cap, SMAC_NET_MSG_WELCOME, 2, 1, 1, 0, 0, 0, welcome_p, 33) == 0);

    CHECK(send(conn_s, (const char *)tx, (int)tx_len, 0) == (ssize_t)tx_len);
    free(tx);

    for (int i = 0; i < 20; ++i) {
        smac_net_client_poll(&c, NULL, NULL, 5);
    }

    CHECK(c.connected == 0);

    intptr_t f1 = (intptr_t)conn_s;
    intptr_t f2 = (intptr_t)listen_s;
    smac_net_i_close(&f1);
    smac_net_i_close(&f2);
    smac_net_client_disconnect(&c);
}

static void test_chat_length_cap(void) {
    smac_net_host host = {0};
    CHECK(smac_net_host_start(&host, 0, "Host", 0) == 0);
    uint16_t port = smac_net_host_port(&host);
    CHECK(port != 0);

    smac_net_client c1 = {0};
    CHECK(smac_net_client_connect(&c1, "127.0.0.1", port, "Client1", 1) == 0);

    for (int i = 0; i < 50; ++i) {
        if (c1.connected && c1.slot >= 1) break;
        smac_net_host_poll(&host, 5);
        smac_net_client_poll(&c1, NULL, NULL, 5);
    }
    CHECK(c1.connected);

    char long_msg[201];
    memset(long_msg, 'A', 200);
    long_msg[200] = '\0';

    CHECK(smac_net_host_broadcast_chat(&host, long_msg) == 0);

    for (int i = 0; i < 50; ++i) {
        if (strlen(c1.last_chat) == 127) break;
        smac_net_host_poll(&host, 5);
        smac_net_client_poll(&c1, NULL, NULL, 5);
    }

    CHECK(strlen(c1.last_chat) == 127);
    CHECK(strlen(host.last_chat) == 127);

    smac_net_client_disconnect(&c1);
    smac_net_host_stop(&host);
}

static void matchmaker_exchange(smac_matchmaker *mm, smac_sys_sock sock,
                                const char *request, unsigned lines,
                                char *reply, size_t reply_size) {
    size_t pending = strlen(request);
    for (unsigned attempt = 0; pending && attempt < 400; ++attempt) {
        int n = (int)send(sock, request, (int)pending, 0);
        if (n > 0) {
            request += n;
            pending -= (size_t)n;
        } else {
            CHECK(n < 0 && smac_net_i_wouldblock());
            CHECK(smac_matchmaker_poll(mm, 5) == 0);
        }
    }
    CHECK(pending == 0);

    size_t len = 0;
    for (unsigned waits = 0; lines && waits < 400;) {
        CHECK(len + 1 < reply_size);
        int n = (int)recv(sock, reply + len, 1, 0);
        if (n > 0) {
            if (reply[len++] == '\n') --lines;
        } else {
            CHECK(n < 0 && smac_net_i_wouldblock());
            CHECK(smac_matchmaker_poll(mm, 5) == 0);
            ++waits;
        }
    }
    CHECK(lines == 0);
    reply[len] = '\0';
}

#ifndef _WIN32
static void test_matchmaker_client_api(void) {
    smac_matchmaker mm;
    CHECK(smac_matchmaker_start(&mm, 0) == 0);
    uint16_t port = smac_matchmaker_port(&mm);
    CHECK(port > 0);

    int done[2];
    CHECK(pipe(done) == 0);
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        close(done[1]);
        struct pollfd stop = {.fd = done[0], .events = POLLIN};
        int rc;
        while ((rc = poll(&stop, 1, 0)) == 0) {
            if (smac_matchmaker_poll(&mm, 5) != 0) break;
        }
        smac_matchmaker_stop(&mm);
        close(done[0]);
        _exit(rc == 1 && (stop.revents & POLLHUP) ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    CHECK(close(done[0]) == 0);
    smac_matchmaker_stop(&mm);

    const char *host = "127.0.0.1";
    smac_mm_room rooms[SMAC_MATCHMAKER_MAX_ROOMS];
    size_t count;
    uint32_t id = 0;
    char token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
    char wrong_token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
    CHECK(smac_matchmaker_register(host, port, 7744, 2, 7, "smax", "Chiron Room",
                                   &id, token, sizeof token) == 0);
    CHECK(id != 0);
    memcpy(wrong_token, token, sizeof wrong_token);
    wrong_token[0] = token[0] == '0' ? '1' : '0';
    CHECK(smac_matchmaker_list(host, port, rooms, COUNT(rooms), &count) == 0);
    CHECK(count == 1);
    CHECK(rooms[0].id == id && strcmp(rooms[0].host, host) == 0);
    CHECK(rooms[0].port == 7744 && rooms[0].cur_players == 2 && rooms[0].max_players == 7);
    CHECK(strcmp(rooms[0].ruleset, "smax") == 0 && strcmp(rooms[0].name, "Chiron Room") == 0);
    CHECK(smac_matchmaker_heartbeat(host, port, id, wrong_token, 3) != 0);
    CHECK(smac_matchmaker_unregister(host, port, id, wrong_token) != 0);
    CHECK(smac_matchmaker_heartbeat(host, port, id, token, 3) == 0);
    CHECK(smac_matchmaker_list(host, port, rooms, COUNT(rooms), &count) == 0);
    CHECK(count == 1 && rooms[0].id == id && rooms[0].cur_players == 3);
    CHECK(smac_matchmaker_unregister(host, port, id, token) == 0);
    CHECK(smac_matchmaker_list(host, port, rooms, COUNT(rooms), &count) == 0);
    CHECK(count == 0);

    CHECK(close(done[1]) == 0);
    int status;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS);
}
#endif

static void test_matchmaker_loopback(void) {
    smac_matchmaker mm;
    CHECK(smac_matchmaker_start(&mm, 0) == 0);
    uint16_t port = smac_matchmaker_port(&mm);
    CHECK(port > 0);

    smac_sys_sock sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    intptr_t fd = (intptr_t)sock;
    CHECK(fd != SMAC_SOCK_BAD);
    CHECK(smac_net_i_nonblock(sock) == 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
        CHECK(smac_net_i_wouldblock());
        int writable, error;
        CHECK(smac_net_i_poll1(fd, 0, 1, 2000, NULL, &writable, &error) == 1);
        CHECK(writable && !error);
        socklen_t len = sizeof error;
        CHECK(getsockopt(sock, SOL_SOCKET, SO_ERROR, (char *)&error, &len) == 0);
        CHECK(error == 0);
    }

    const char *registration = "REGISTER 7744 2 7 smax Chiron Room\n";
    char reply[256], expected[256], command[64];
    char token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
    char wrong_token[SMAC_MATCHMAKER_TOKEN_LEN + 1];
    uint32_t id;
    matchmaker_exchange(&mm, sock, registration, 1, reply, sizeof reply);
    CHECK(sscanf(reply, "OK %" SCNu32 " %16s", &id, token) == 2 && id != 0);
    CHECK(strlen(token) == SMAC_MATCHMAKER_TOKEN_LEN &&
          strspn(token, "0123456789abcdef") == SMAC_MATCHMAKER_TOKEN_LEN);
    snprintf(expected, sizeof expected, "OK %" PRIu32 " %s\n", id, token);
    CHECK(strcmp(reply, expected) == 0);
    memcpy(wrong_token, token, sizeof wrong_token);
    wrong_token[0] = token[0] == '0' ? '1' : '0';

    matchmaker_exchange(&mm, sock, "LIST\n", 2, reply, sizeof reply);
    snprintf(expected, sizeof expected,
             "ROOMS 1\nROOM %" PRIu32 " 127.0.0.1 7744 2 7 smax Chiron Room\n", id);
    CHECK(strcmp(reply, expected) == 0);
    CHECK(strstr(reply, token) == NULL);

    snprintf(command, sizeof command, "HEARTBEAT %" PRIu32 " %s\n", id, wrong_token);
    matchmaker_exchange(&mm, sock, command, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ERR unauthorized\n") == 0);
    snprintf(command, sizeof command, "UNREGISTER %" PRIu32 " %s\n", id, wrong_token);
    matchmaker_exchange(&mm, sock, command, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ERR unauthorized\n") == 0);
    snprintf(command, sizeof command, "HEARTBEAT %" PRIu32 " %s\n", id, token);
    matchmaker_exchange(&mm, sock, command, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "OK\n") == 0);

    matchmaker_exchange(&mm, sock, "FOOBAR\n", 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ERR bad_request\n") == 0);

    char oversized[302];
    memset(oversized, 'A', 300);
    oversized[300] = '\n';
    oversized[301] = '\0';
    matchmaker_exchange(&mm, sock, oversized, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ERR line_too_long\n") == 0);

    snprintf(command, sizeof command, "UNREGISTER %" PRIu32 " %s\n", id, token);
    matchmaker_exchange(&mm, sock, command, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "OK\n") == 0);
    matchmaker_exchange(&mm, sock, "LIST\n", 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ROOMS 0\n") == 0);

    for (size_t i = 0; i < SMAC_MATCHMAKER_MAX_ROOMS; ++i) {
        if (i == SMAC_MATCHMAKER_MAX_ROOMS_PER_HOST) {
            matchmaker_exchange(&mm, sock, registration, 1, reply, sizeof reply);
            CHECK(strcmp(reply, "ERR quota\n") == 0);
            mm.max_rooms_per_host = SMAC_MATCHMAKER_MAX_ROOMS;
        }
        matchmaker_exchange(&mm, sock, registration, 1, reply, sizeof reply);
        CHECK(sscanf(reply, "OK %" SCNu32 " %16s", &id, token) == 2 && id != 0);
        CHECK(strlen(token) == SMAC_MATCHMAKER_TOKEN_LEN &&
              strspn(token, "0123456789abcdef") == SMAC_MATCHMAKER_TOKEN_LEN);
        snprintf(expected, sizeof expected, "OK %" PRIu32 " %s\n", id, token);
        CHECK(strcmp(reply, expected) == 0);
    }
    matchmaker_exchange(&mm, sock, registration, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ERR full\n") == 0);

    /* Refresh the first room so all rooms expire even across a clock tick. */
    snprintf(command, sizeof command, "HEARTBEAT %" PRIu32 " %s\n",
             mm.rooms[0].id, mm.rooms[0].token);
    matchmaker_exchange(&mm, sock, command, 1, reply, sizeof reply);
    CHECK(strcmp(reply, "OK\n") == 0);
    smac_matchmaker_expire(&mm, mm.rooms[0].last_seen_sec + mm.ttl_sec + 1);
    matchmaker_exchange(&mm, sock, "LIST\n", 1, reply, sizeof reply);
    CHECK(strcmp(reply, "ROOMS 0\n") == 0);

    smac_net_i_close(&fd);
    smac_matchmaker_stop(&mm);
#ifndef _WIN32
    test_matchmaker_client_api();
#endif
}

int main(void) {
    CHECK(smac_net_init() == 0);

    smac_net_host z_host = {0};
    smac_net_client z_client = {0};
    smac_net_discover z_disc = {0};
    smac_net_host_stop(&z_host);
    smac_net_client_disconnect(&z_client);
    smac_net_discover_stop(&z_disc);

    test_host_two_clients_turn_sync_and_desync();
    test_unused_refused_port_connect_cleanup();
    test_unauthenticated_pre_hello_frames_ignored();
    test_bye_followed_by_welcome_in_same_stream();
    test_chat_length_cap();
    test_matchmaker_loopback();

    smac_net_shutdown();
    return 0;
}
