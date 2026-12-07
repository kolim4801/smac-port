/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <inttypes.h>
#include "ui/session.h"
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "perf_l2:%d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)
enum { WIDTH = 800, HEIGHT = 600, FRAMES = 60, FACTIONS = 7, ROUNDS = 4 };
static smac_session session;
static smac_cvr_object object = {.lod_count = 1};
static void cleanup(void) {
    smac_cvr *model = &session.assets.models[SMAC_ISO_MODEL_INFANTRY];
    if (model->objects == &object) *model = (smac_cvr){0};
    smac_session_close(&session);
}
static double now_ms(void) {
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return 1000.0 * ts.tv_sec + ts.tv_nsec / 1000000.0;
}
static int read_proc_kib(const char *key, size_t *out_kib)
{
    FILE *file = fopen("/proc/self/status", "r");
    if (!file) return -1;
    char line[256], unit[8];
    size_t len = strlen(key), value;
    int rc = -1;
    while (fgets(line, sizeof line, file)) {
        if (strncmp(line, key, len) || sscanf(line + len, "%zu %7s", &value, unit) != 2 ||
            strcmp(unit, "kB")) continue;
        *out_kib = value;
        rc = 0;
        break;
    }
    fclose(file);
    return rc;
}
static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static double percentile(const double *sorted, size_t count, unsigned pct) {
    return sorted[(count * pct + 99) / 100 - 1];
}
static void setup_synthetic(void)
{
    static smac_chassis chassis = {.speed = 1};
    static smac_weapon weapon = {.offense = 1};
    static smac_defense defense = {.defense = 1};
    static const smac_rules rules = {
        .chassis = &chassis, .chassis_count = 1, .weapons = &weapon, .weapon_count = 1,
        .defenses = &defense, .defense_count = 1
    };
    smac_map_tile tiles[3200];
    smac_sav_base bases[FACTIONS] = {0};
    smac_sav_vehicle units[FACTIONS * 4] = {0};
    smac_sav_prototype proto = {.name = "Infantry", .cost = 4, .preq_tech = SMAC_PREQ_NONE};
    smac_sav sav = {
        .map = {.axis_x = 80, .axis_y = 80, .tiles = tiles, .tile_count = 3200},
        .bases = bases, .base_count = FACTIONS, .vehicles = units, .vehicle_count = FACTIONS * 4,
        .prototypes = &proto, .prototype_count = 1
    };
    for (size_t i = 0; i < 3200; ++i)
        tiles[i] = (smac_map_tile){{(3 + (i / 80 + i % 40) % 4) << 5, 0, 0, 1, 0xfe,
                                    (i % 3) << 6, ((i / 7) % 3) << 6, 0xff,
                                    i % 11 == 0 ? SMAC_ITEM_FUNGUS : 0}};
    for (int i = 0; i < FACTIONS; ++i) {
        int x = 26 + 4 * i, y = 40 + 4 * (i % 2);
        sav.factions[i].active = 1;
        bases[i] = (smac_sav_base){.x = x, .y = y, .faction_id = i + 1, .pop_size = 3};
        snprintf(bases[i].name, sizeof bases[i].name, "Base %d", i + 1);
        for (int j = 0; j < 4; ++j)
            units[4 * i + j] = (smac_sav_vehicle){
                .x = x + j - 1, .y = y + j - 1, .faction_id = i + 1, .home_base_id = i
            };
    }
    CHECK(smac_world_init_from_sav(&session.world, &rules, &sav, 123, 0x02) == 0);
    CHECK(session.world.base_count == FACTIONS && session.world.unit_count == FACTIONS * 4);
    session.fb = calloc(WIDTH * HEIGHT, sizeof *session.fb);
    CHECK(session.fb);
    smac_ui_init(&session.ui, &session.world, NULL, WIDTH, HEIGHT);
    smac_iso_assets_init(&session.assets);
    static smac_cvr_lod lod = {.voxel_scale = 1, .dims = {1, 1, 1}, .voxel_count = 1};
    static smac_cvr_voxel voxel = {.color_index = 149};
    static smac_cvr_frame frame = {.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1}};
    session.assets.models[SMAC_ISO_MODEL_INFANTRY] = (smac_cvr){
        .objects = &object, .object_count = 1, .lods = &lod, .lod_count = 1, .voxels = &voxel,
        .voxel_count = 1, .frames = &frame, .frame_count = 1, .frame_count_total = 1
    };
    session.assets.has_model[SMAC_ISO_MODEL_INFANTRY] = 1;
}
int main(void)
{
    CHECK(atexit(cleanup) == 0);
    const char *dir = getenv("SMAC_OWNER_DIR"), *skip = getenv("SMAC_PERF_SKIP_TIMING");
    int asan = 0;
#ifdef __SANITIZE_ADDRESS__
    asan = 1;
#endif
    if (dir && *dir)
        CHECK(smac_session_open(&session, &(smac_session_cfg){.data_dir = dir, .vw = WIDTH, .vh = HEIGHT}, NULL) == 0);
    else
        setup_synthetic();
    CHECK(session.ui.screen == SMAC_UI_SCREEN_MAP);
    double frames[FRAMES], commands[FRAMES + FRAMES / 10], rounds[ROUNDS];
    size_t ncmd = 0;
    for (int i = 0; i < FRAMES; ++i) {
        double start = now_ms();
        CHECK(smac_ui_handle_event(&session.ui, &session.world, NULL,
                                   &(smac_input_event){.cmd = SMAC_CMD_PAN, .dx = 12}) == 1);
        commands[ncmd++] = now_ms() - start;
        start = now_ms();
        CHECK(smac_ui_render(&session.ui, &session.world, &session.assets, session.fb, WIDTH, HEIGHT) == 0);
        frames[i] = now_ms() - start;
        if (i % 10 == 9) {
            start = now_ms();
            CHECK(smac_ui_handle_event(&session.ui, &session.world, NULL,
                                       &(smac_input_event){.cmd = SMAC_CMD_CURSOR_RIGHT}) == 1);
            commands[ncmd++] = now_ms() - start;
        }
    }
    smac_world *world = &session.world;
    uint32_t first_turn = world->turn;
    for (unsigned r = 0; r < ROUNDS; ++r) {
        double start = now_ms();
        for (unsigned f = 1; f <= FACTIONS; ++f)
            CHECK(world->active_faction == f && smac_world_end_turn(world) == 0);
        rounds[r] = now_ms() - start;
    }
    CHECK(world->turn == first_turn + ROUNDS && world->active_faction == 1);
    qsort(frames, FRAMES, sizeof *frames, cmp_double);
    qsort(commands, ncmd, sizeof *commands, cmp_double);
    qsort(rounds, ROUNDS, sizeof *rounds, cmp_double);
    double p50 = percentile(frames, FRAMES, 50), p95 = percentile(frames, FRAMES, 95);
    double p99 = percentile(frames, FRAMES, 99), cmd95 = percentile(commands, ncmd, 95);
    double round95 = percentile(rounds, ROUNDS, 95);
    const smac_voxel_cache *cache = &session.assets.voxel_cache;
    size_t bytes = 0, rss = 0, hwm = 0;
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        const smac_voxel_sprite *sprite = &cache->entries[i].sprite;
        if (sprite->rgba) bytes += (size_t)sprite->width * sprite->height * sizeof *sprite->rgba;
    }
    CHECK(cache->count <= SMAC_VOXEL_CACHE_CAPACITY && bytes <= 1024 * 1024);
    CHECK(read_proc_kib("VmRSS:", &rss) == 0 && read_proc_kib("VmHWM:", &hwm) == 0);
    CHECK(asan || (rss <= 192 * 1024 && hwm <= 320 * 1024));
    if (!asan && !(skip && strcmp(skip, "1") == 0)) {
        if (p95 > 33.3 || p99 > 50.0) fprintf(stderr, "frame max=%.2fms\n", frames[FRAMES - 1]);
        CHECK(p95 <= 33.3 && p99 <= 50.0);
        CHECK(cmd95 <= 50.0 && commands[ncmd - 1] <= 100.0);
        CHECK(round95 <= 2000.0 && rounds[ROUNDS - 1] <= 4000.0);
    }
    printf("perf_l2: frame_p50=%.2fms frame_p95=%.2fms frame_p99=%.2fms cmd_p95=%.3fms "
           "round_p95=%.2fms rss_mib=%.1f hwm_mib=%.1f voxel_kib=%.1f ok\n",
           p50, p95, p99, cmd95, round95, rss / 1024.0, hwm / 1024.0, bytes / 1024.0);
    return EXIT_SUCCESS;
}
