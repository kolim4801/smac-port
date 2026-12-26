#define _POSIX_C_SOURCE 200809L
#include "render/postfx.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#include <pthread.h>
#endif

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

static uint8_t cloud_mul_u8[64 * 64];
static uint16_t vig_x[4096], vig_y[4096];
static unsigned vig_vw, vig_mh;
static int luts_ready;

static void init_luts(void)
{
    if (luts_ready) return;
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 64; ++x) {
            unsigned a = (x + y * 2u) & 63u, b = (x * 2u + 64u - y) & 63u;
            a = a < 32u ? a : 63u - a;
            b = b < 32u ? b : 63u - b;
            cloud_mul_u8[y * 64u + x] = (uint8_t)(255u - (a * b * 39u) / (31u * 31u));
        }
    }
    luts_ready = 1;
}

typedef struct {
    uint32_t *fb;
    const uint32_t *bloom;
    unsigned vw, bw, coff;
} postfx_job;

static unsigned postfx_scale(uint32_t pixel, unsigned x, unsigned vy,
                             const uint8_t *crow, unsigned coff)
{
    unsigned vx = vy && x < 4096u ? vig_x[x] : 0u;
    unsigned vig = vx ? 255u - ((vx * vy * 31u) >> 16) : 255u;
    unsigned cloud = (pixel & 0xE0E0E000u) ? crow[(x + coff) & 63u] : 255u;
    unsigned prod = cloud * vig + 128u;
    return (prod + (prod >> 8)) >> 8;
}

static uint32_t postfx_scalar(uint32_t pixel, unsigned scale, uint32_t bloom)
{
    uint32_t out = 255u;
    for (unsigned shift = 8; shift <= 24; shift += 8) {
        uint16_t prod = (uint16_t)(((pixel >> shift) & 255u) * scale + 128u);
        unsigned v = ((prod + (prod >> 8)) >> 8) + ((bloom >> shift) & 255u);
        out |= (v > 255u ? 255u : v) << shift;
    }
    return out;
}

static void postfx_rows(unsigned first, unsigned end, const postfx_job *job)
{
    for (unsigned y = first; y < end; ++y) {
        unsigned vy = y < 4096u ? vig_y[y] : 0u;
        const uint8_t *crow = cloud_mul_u8 + (((y + job->coff) & 63u) << 6);
        const uint32_t *a_row = job->bloom ? job->bloom + (size_t)(y >> 2) * job->bw : NULL;
        const int row_has_vig = (vy != 0u);
        const int row_has_bloom = (a_row != NULL);
        uint32_t *row = job->fb + (size_t)y * job->vw;
        unsigned x = 0;
        for (; job->vw - x >= 4u; x += 4u) {
            uint8_t scale[4];
            unsigned all_255 = 1u;
            uint32_t bpx = row_has_bloom ? a_row[x >> 2] : 0u;
            for (unsigned j = 0; j < 4u; ++j) {
                uint32_t pixel = row[x + j];
                scale[j] = (uint8_t)(row_has_vig ? postfx_scale(pixel, x + j, vy, crow, job->coff) :
                    ((pixel & 0xE0E0E000u) ? crow[(x + j + job->coff) & 63u] : 255u));
                all_255 &= scale[j] == 255u;
            }
            if (all_255 && !bpx) {
                for (unsigned j = 0; j < 4u; ++j) row[x + j] |= 255u;
                continue;
            }
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
            uint8x16_t pixels = vld1q_u8((const uint8_t *)(row + x));
            if (!all_255) {
                uint32_t m4[4];
                for (unsigned j = 0; j < 4u; ++j) m4[j] = 0x01010101u * scale[j];
                uint8x16_t mult = vreinterpretq_u8_u32(vld1q_u32(m4));
                uint16x8_t rounding = vdupq_n_u16(128);
                uint16x8_t lo = vaddq_u16(vmull_u8(vget_low_u8(pixels), vget_low_u8(mult)), rounding);
                uint16x8_t hi = vaddq_u16(vmull_u8(vget_high_u8(pixels), vget_high_u8(mult)), rounding);
                lo = vaddq_u16(lo, vshrq_n_u16(lo, 8));
                hi = vaddq_u16(hi, vshrq_n_u16(hi, 8));
                pixels = vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8));
            }
            if (bpx) pixels = vqaddq_u8(pixels, vreinterpretq_u8_u32(vdupq_n_u32(bpx)));
            vst1q_u32(row + x, vorrq_u32(vreinterpretq_u32_u8(pixels), vdupq_n_u32(255u)));
#elif defined(__SSE2__)
            __m128i pixels = _mm_loadu_si128((const __m128i *)(const void *)(row + x));
            if (!all_255) {
                uint32_t m4[4];
                for (unsigned j = 0; j < 4u; ++j) m4[j] = 0x01010101u * scale[j];
                __m128i mult = _mm_loadu_si128((const __m128i *)(const void *)m4);
                __m128i zero = _mm_setzero_si128(), rounding = _mm_set1_epi16(128);
                __m128i lo = _mm_mullo_epi16(_mm_unpacklo_epi8(pixels, zero), _mm_unpacklo_epi8(mult, zero));
                __m128i hi = _mm_mullo_epi16(_mm_unpackhi_epi8(pixels, zero), _mm_unpackhi_epi8(mult, zero));
                lo = _mm_add_epi16(lo, rounding);
                hi = _mm_add_epi16(hi, rounding);
                lo = _mm_srli_epi16(_mm_add_epi16(lo, _mm_srli_epi16(lo, 8)), 8);
                hi = _mm_srli_epi16(_mm_add_epi16(hi, _mm_srli_epi16(hi, 8)), 8);
                pixels = _mm_packus_epi16(lo, hi);
            }
            if (bpx) pixels = _mm_adds_epu8(pixels, _mm_set1_epi32((int)bpx));
            pixels = _mm_or_si128(pixels, _mm_set1_epi32(255));
            _mm_storeu_si128((__m128i *)(void *)(row + x), pixels);
#else
            for (unsigned j = 0; j < 4u; ++j)
                row[x + j] = postfx_scalar(row[x + j], scale[j], bpx);
#endif
        }
        for (; x < job->vw; ++x) {
            uint32_t pixel = row[x];
            unsigned scale = row_has_vig ? postfx_scale(pixel, x, vy, crow, job->coff) :
                ((pixel & 0xE0E0E000u) ? crow[(x + job->coff) & 63u] : 255u);
            uint32_t bpx = row_has_bloom ? a_row[x >> 2] : 0u;
            row[x] = postfx_scalar(row[x], scale, bpx);
        }
    }
}

#if defined(__linux__)
typedef struct {
    pthread_mutex_t mutex, dispatch_mutex;
    pthread_cond_t start, done;
    pthread_t threads[3];
    postfx_job job;
    unsigned height, generation, pending, created;
    int stopping, available;
} postfx_pool;

static postfx_pool pool = {
    .mutex = PTHREAD_MUTEX_INITIALIZER,
    .dispatch_mutex = PTHREAD_MUTEX_INITIALIZER,
    .start = PTHREAD_COND_INITIALIZER,
    .done = PTHREAD_COND_INITIALIZER
};
static pthread_once_t pool_once = PTHREAD_ONCE_INIT;
static unsigned worker_ids[3] = {1u, 2u, 3u};

static void *postfx_worker(void *arg)
{
    unsigned id = *(const unsigned *)arg, seen = 0;
    pthread_mutex_lock(&pool.mutex);
    for (;;) {
        while (!pool.stopping && seen == pool.generation)
            pthread_cond_wait(&pool.start, &pool.mutex);
        if (pool.stopping) break;
        seen = pool.generation;
        postfx_job job = pool.job;
        unsigned first = (unsigned)((uint64_t)pool.height * id / 4u);
        unsigned end = (unsigned)((uint64_t)pool.height * (id + 1u) / 4u);
        pthread_mutex_unlock(&pool.mutex);
        postfx_rows(first, end, &job);
        pthread_mutex_lock(&pool.mutex);
        if (--pool.pending == 0u) pthread_cond_signal(&pool.done);
    }
    pthread_mutex_unlock(&pool.mutex);
    return NULL;
}

static void postfx_pool_shutdown(void)
{
    pthread_mutex_lock(&pool.mutex);
    pool.stopping = 1;
    pthread_cond_broadcast(&pool.start);
    pthread_mutex_unlock(&pool.mutex);
    for (unsigned i = 0; i < pool.created; ++i) pthread_join(pool.threads[i], NULL);
    pthread_cond_destroy(&pool.start);
    pthread_cond_destroy(&pool.done);
    pthread_mutex_destroy(&pool.mutex);
    pthread_mutex_destroy(&pool.dispatch_mutex);
}

static void postfx_pool_init(void)
{
    if (atexit(postfx_pool_shutdown) != 0) return;
    for (unsigned i = 0; i < 3u; ++i) {
        if (pthread_create(&pool.threads[i], NULL, postfx_worker, &worker_ids[i]) != 0) return;
        ++pool.created;
    }
    pool.available = 1;
}
#endif

static void postfx_dispatch(const postfx_job *job, unsigned height)
{
#if defined(__linux__)
    if ((uint64_t)job->vw * height >= 200000u && height >= 16u) {
        pthread_once(&pool_once, postfx_pool_init);
        if (pool.available) {
            pthread_mutex_lock(&pool.dispatch_mutex);
            pthread_mutex_lock(&pool.mutex);
            pool.job = *job;
            pool.height = height;
            pool.pending = 3u;
            ++pool.generation;
            pthread_cond_broadcast(&pool.start);
            pthread_mutex_unlock(&pool.mutex);
            postfx_rows(0, height / 4u, job);
            pthread_mutex_lock(&pool.mutex);
            while (pool.pending) pthread_cond_wait(&pool.done, &pool.mutex);
            pthread_mutex_unlock(&pool.mutex);
            pthread_mutex_unlock(&pool.dispatch_mutex);
            return;
        }
    }
#endif
    postfx_rows(0, height, job);
}

static uint32_t blur3(uint32_t a, uint32_t b, uint32_t c)
{
    unsigned r = ((a >> 24) + 2u * (b >> 24) + (c >> 24)) >> 2;
    unsigned g = (((a >> 16) & 255u) + 2u * ((b >> 16) & 255u) + ((c >> 16) & 255u)) >> 2;
    unsigned bl = (((a >> 8) & 255u) + 2u * ((b >> 8) & 255u) + ((c >> 8) & 255u)) >> 2;
    return (r << 24) | (g << 16) | (bl << 8);
}

static int in_sight(const smac_world *w, const uint8_t *sight_map,
                    int32_t x, int32_t y, uint8_t viewer)
{
    if (!viewer) return 1;
    if (!smac_world_tile_visible(w, x, y, viewer)) return 0;
    if (!sight_map) return smac_world_tile_in_sight(w, x, y, viewer);
    size_t tile;
    return !smac_world_tile_index(w, x, y, &tile) && sight_map[tile];
}

static void speck(uint32_t *fb, unsigned vw, unsigned h, int64_t x, int64_t y, uint32_t color)
{
    if (x >= 0 && y >= 0 && (uint64_t)x < vw && (uint64_t)y < h)
        fb[(size_t)y * vw + (size_t)x] = color;
}

static void particles(uint32_t *fb, unsigned vw, unsigned vh, unsigned h,
                      const smac_world *w, smac_iso_assets *assets, const smac_iso_camera *cam,
                      uint8_t viewer, uint32_t tick)
{
    const uint8_t *sight_map = assets ? smac_iso_get_sight_map(w, assets, viewer) : NULL;
    size_t count = w->units ? w->unit_count : 0;
    if (count > 256u) count = 256u;
    for (size_t i = 0; i < count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        int32_t sx, sy;
        if (!u->alive || u->hp <= 0 || (int)u->hp * 2 >= u->max_hp ||
            !in_sight(w, sight_map, u->x, u->y, viewer) ||
            smac_iso_tile_to_screen(w, cam, viewer, u->x, u->y, vw, vh, &sx, &sy)) continue;
        unsigned phase = (tick + u->id * 13u) & 15u;
        speck(fb, vw, h, (int64_t)sx - 2 + (phase & 1u), (int64_t)sy - 5 - phase / 2u, 0xaaa19affu);
        speck(fb, vw, h, (int64_t)sx + 2 - (phase & 1u), (int64_t)sy - 4 - ((phase + 7u) & 15u) / 2u, 0xffa43fffu);
    }
    for (int dy = -14; dy <= 14; ++dy) {
        for (int dx = -14; dx <= 14; ++dx) {
            int64_t tx = (int64_t)cam->center_x + dx, ty = (int64_t)cam->center_y + dy;
            if (tx < INT32_MIN || tx > INT32_MAX || ty < INT32_MIN || ty > INT32_MAX) continue;
            const smac_sim_tile *t = smac_world_tile_at_const(w, (int32_t)tx, (int32_t)ty);
            if (!t || !(t->items & (SMAC_ITEM_BOREHOLE | SMAC_ITEM_MONOLITH)) ||
                !in_sight(w, sight_map, (int32_t)tx, (int32_t)ty, viewer)) continue;
            int32_t sx, sy;
            if (smac_iso_tile_to_screen(w, cam, viewer, (int32_t)tx, (int32_t)ty, vw, vh, &sx, &sy)) continue;
            unsigned phase = (tick + (uint32_t)tx * 7u + (uint32_t)ty * 11u) & 15u;
            if (t->items & SMAC_ITEM_BOREHOLE) {
                speck(fb, vw, h, (int64_t)sx - 2 + (phase & 1u), (int64_t)sy - phase / 2u, 0xffa83fffu);
                speck(fb, vw, h, (int64_t)sx + 2 - (phase & 1u), (int64_t)sy - ((phase + 8u) & 15u) / 2u, 0xffd065ffu);
            }
            if (t->items & SMAC_ITEM_MONOLITH) {
                static const int8_t orbit[8][2] = {{-4,0},{-3,-2},{0,-3},{3,-2},{4,0},{3,2},{0,3},{-3,2}};
                unsigned k = (phase >> 1) & 7u;
                speck(fb, vw, h, (int64_t)sx + orbit[k][0], (int64_t)sy - 5 + orbit[k][1], 0x80f8ffffu);
                k = (k + 4u) & 7u;
                speck(fb, vw, h, (int64_t)sx + orbit[k][0], (int64_t)sy - 5 + orbit[k][1], 0xffd870ffu);
            }
        }
    }
}

void smac_postfx_apply_map(uint32_t *fb, unsigned vw, unsigned vh, unsigned map_h,
                           smac_iso_assets *assets, const smac_world *w,
                           const smac_iso_camera *cam, uint8_t viewer_faction,
                           uint32_t anim_tick, uint8_t graphics_mode)
{
    if (graphics_mode < 2u || !fb || !vw || !vh || !map_h) return;
    if (map_h > vh) map_h = vh;
    init_luts();
    if (w && cam && map_h > 8u) particles(fb, vw, vh, map_h, w, assets, cam, viewer_faction, anim_tick);

    unsigned bw = vw / 4u + (vw % 4u != 0u), bh = map_h / 4u + (map_h % 4u != 0u);
    uint32_t *a = NULL, *b = NULL;
    if (assets && (size_t)bw <= SIZE_MAX / bh && (size_t)bw * bh <= SIZE_MAX / sizeof *a) {
        size_t n = (size_t)bw * bh;
        if (n > assets->bloom_cap || !assets->bloom_buf_a || !assets->bloom_buf_b) {
            uint32_t *na = malloc(n * sizeof *na), *nb = malloc(n * sizeof *nb);
            if (na && nb) {
                free(assets->bloom_buf_a); free(assets->bloom_buf_b);
                assets->bloom_buf_a = na; assets->bloom_buf_b = nb; assets->bloom_cap = n;
            } else { free(na); free(nb); }
        }
        if (assets->bloom_cap >= n && assets->bloom_buf_a && assets->bloom_buf_b) {
            a = assets->bloom_buf_a; b = assets->bloom_buf_b;
            assets->bloom_w = bw; assets->bloom_h = bh;
        }
    }
    int any_bloom = 0;
    if (a) {
        for (unsigned y = 0; y < bh; ++y) for (unsigned x = 0; x < bw; ++x) {
            uint32_t p = fb[(size_t)(y * 4u) * vw + x * 4u];
            unsigned r = p >> 24, g = (p >> 16) & 255u, bl = (p >> 8) & 255u;
            if (r >= 180u || g >= 180u || bl >= 180u ||
                (r >= 130u && bl >= 110u && r > g + 35u) || (g >= 150u && bl >= 175u)) {
                r = r > 100u ? r - 100u : 0u; g = g > 100u ? g - 100u : 0u; bl = bl > 100u ? bl - 100u : 0u;
                a[(size_t)y * bw + x] = (r << 24) | (g << 16) | (bl << 8);
                if (a[(size_t)y * bw + x]) any_bloom = 1;
            } else a[(size_t)y * bw + x] = 0;
        }
    }
    if (any_bloom) {
        for (unsigned y = 0; y < bh; ++y) for (unsigned x = 0; x < bw; ++x) {
            size_t i = (size_t)y * bw + x;
            b[i] = blur3(a[i - (x > 0u)], a[i], a[i + (x + 1u < bw)]);
        }
        for (unsigned y = 0; y < bh; ++y) for (unsigned x = 0; x < bw; ++x) {
            size_t i = (size_t)y * bw + x;
            uint32_t v = blur3(b[i - (y > 0u ? bw : 0u)], b[i], b[i + (y + 1u < bh ? bw : 0u)]);
            a[i] = (((v >> 24) * 120u >> 8) << 24) |
                   ((((v >> 16) & 255u) * 120u >> 8) << 16) |
                   ((((v >> 8) & 255u) * 120u >> 8) << 8);
        }
    }
    if (vw != vig_vw || map_h != vig_mh) {
        unsigned nx = vw < 4096u ? vw : 4096u;
        unsigned ny = map_h < 4096u ? map_h : 4096u;
        for (unsigned x = 0; x < nx; ++x) {
            unsigned ex = x < vw - 1u - x ? x : vw - 1u - x;
            vig_x[x] = (uint16_t)(ex < vw / 4u ? 256u - (unsigned)((uint64_t)ex * 1024u / vw) : 0u);
        }
        for (unsigned y = 0; y < ny; ++y) {
            unsigned ey = y < map_h - 1u - y ? y : map_h - 1u - y;
            vig_y[y] = (uint16_t)(ey < map_h / 4u ? 256u - (unsigned)((uint64_t)ey * 1024u / map_h) : 0u);
        }
        vig_vw = vw;
        vig_mh = map_h;
    }
    postfx_job job = {fb, any_bloom ? a : NULL, vw, bw, anim_tick / 5u};
    postfx_dispatch(&job, map_h);
}
