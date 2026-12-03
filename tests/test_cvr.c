/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/cvr.h"
#include "fmt/txt.h"
#include "vfs/vfs.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do {                                                     \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        goto cleanup;                                                        \
    }                                                                        \
} while (0)

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
    int failed;
} byte_buffer;

static void append(byte_buffer *buf, const void *data, size_t len)
{
    if (buf->failed || len == 0u)
        return;
    if (len > buf->cap - buf->len) {
        size_t cap = 2u * buf->cap + len;
        uint8_t *next = realloc(buf->data, cap);

        if (next == NULL) {
            buf->failed = 1;
            return;
        }
        buf->data = next;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
}

static void append_le16(byte_buffer *buf, uint16_t value)
{
    const uint8_t bytes[] = {(uint8_t)value, (uint8_t)(value >> 8u)};
    append(buf, bytes, sizeof bytes);
}

static void put_le32(uint8_t *dst, uint32_t value)
{
    for (size_t i = 0; i < 4u; ++i)
        dst[i] = (uint8_t)(value >> (8u * i));
}

static void append_le32(byte_buffer *buf, uint32_t value)
{
    uint8_t bytes[4];
    put_le32(bytes, value);
    append(buf, bytes, sizeof bytes);
}

static void append_f32(byte_buffer *buf, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    append_le32(buf, bits);
}

static size_t begin_chunk(byte_buffer *buf, uint32_t id)
{
    size_t start = buf->len;
    append_le32(buf, id);
    append_le32(buf, 0u);
    return start;
}

static void end_chunk(byte_buffer *buf, size_t start)
{
    if (!buf->failed)
        put_le32(buf->data + start + 4u, (uint32_t)(buf->len - start));
}

static void append_voxel(byte_buffer *buf, unsigned op, uint16_t norm, uint8_t col)
{
    const uint8_t bytes[] = {(uint8_t)((op << 3u) | (norm >> 8u)), (uint8_t)norm, col};
    append(buf, bytes, sizeof bytes);
}

static void name_chunk(byte_buffer *buf, uint32_t id, const char *name)
{
    size_t start = begin_chunk(buf, id);
    append(buf, name, strlen(name));
    end_chunk(buf, start);
}

static const char *const names[] = {"part_a", "", "anchor"};
enum {
    SINGLE_LOD_SIZE = 42 + 2 * 3 + 5,
    SUBBLOCK_LOD_SIZE = 42 + 2 * (32 + 2 * 3) + 5
};

static const struct {
    uint32_t flags, size, remaining;
    float scale;
    int16_t dims[3], min[3], start[3];
} lod_headers[] = {
    {0x0bu, SUBBLOCK_LOD_SIZE, SUBBLOCK_LOD_SIZE + SINGLE_LOD_SIZE,
     2.0f, {5, 3, 3}, {-2, -1, -1}, {0, 0, 0}},
    {0x08u, SINGLE_LOD_SIZE, SINGLE_LOD_SIZE, 4.0f, {1, 1, 1}, {0, 0, 0}, {1, 0, 0}},
    {0u, SINGLE_LOD_SIZE, SINGLE_LOD_SIZE, 3.0f, {3, 3, 3}, {-1, -1, -1}, {1, -1, 0}}
};

static void append_lod(byte_buffer *buf, size_t lod)
{
    append_le32(buf, lod_headers[lod].flags);
    append_le32(buf, lod_headers[lod].remaining);
    append_f32(buf, lod_headers[lod].scale);
    append_le32(buf, lod_headers[lod].size);
    append_le32(buf, lod_headers[lod].size - 1u);
    for (size_t a = 0; a < 3u; ++a)
        append_le16(buf, (uint16_t)lod_headers[lod].dims[a]);
    for (size_t a = 0; a < 3u; ++a)
        append_le16(buf, (uint16_t)lod_headers[lod].min[a]);
    for (size_t a = 0; a < 3u; ++a)
        append_le16(buf, (uint16_t)lod_headers[lod].start[a]);
    append_le32(buf, 2u);

    if (lod == 0u) {
        for (int center = -1; center <= 1; center += 2) {
            const int16_t header[] = {center, 0, 0, -1, -1, -1, 3, 3, 3, 1, 0, 0};
            for (size_t i = 0; i < sizeof header / sizeof header[0]; ++i)
                append_le16(buf, (uint16_t)header[i]);
            append_le32(buf, 2u);
            append_le32(buf, 0u);
            append_voxel(buf, 4u, (uint16_t)(0x321 + center), (uint8_t)(20 + center));
            append_voxel(buf, 26u, 0u, 0u);
        }
    } else if (lod == 1u) {
        append_voxel(buf, 4u, 0x7ffu, 255u);
        append_voxel(buf, 26u, 0u, 0u);
    } else {
        append_voxel(buf, 4u, 0x100u, 42u);
        append_voxel(buf, 7u, 0x055u, 43u);
    }
    append(buf, "\0\0\0\0\0", 5u);
}

static void build_synth_cvr(byte_buffer *buf, uint32_t ver_bits, int with_highcolor, int with_mesh)
{
    size_t root = begin_chunk(buf, 0x00525643u); /* CVR followed by NUL */
    size_t field = begin_chunk(buf, 0x01000000u);
    append_le32(buf, ver_bits);
    end_chunk(buf, field);
    name_chunk(buf, 0x02000000u, "test_src");

    size_t palette = begin_chunk(buf, 0x03000000u);
    name_chunk(buf, 0x01010000u, "test_pal");
    field = begin_chunk(buf, 0x01020000u);
    const uint8_t range[] = {10u, 245u};
    append(buf, range, sizeof range);
    for (size_t i = 0; i < 768u; ++i) {
        uint8_t entry = (uint8_t)(i * 3u);
        append(buf, &entry, 1u);
    }
    for (size_t i = 0; i < 6144u; ++i) {
        uint8_t entry = (uint8_t)(i * 5u);
        append(buf, &entry, 1u);
    }
    end_chunk(buf, field);
    if (with_highcolor) {
        field = begin_chunk(buf, 0x01030000u);
        append_le16(buf, 236u);
        append_le16(buf, 2u);
        for (size_t i = 0; i < 6144u; ++i)
            append_le16(buf, (uint16_t)(0x1234u + i * 7u));
        end_chunk(buf, field);
    }
    end_chunk(buf, palette);

    size_t scene = begin_chunk(buf, 0x04000000u);
    name_chunk(buf, 0x04010000u, "test_scene");
    field = begin_chunk(buf, 0x04020000u);
    append_le32(buf, 3u);
    end_chunk(buf, field);
    field = begin_chunk(buf, 0x04030000u);
    append_le32(buf, 2u);
    end_chunk(buf, field);
    for (size_t i = 0; i < 3u; ++i) {
        size_t obj = begin_chunk(buf, 0x04040000u);
        name_chunk(buf, 0x04040100u, names[i]);
        if (with_mesh && i < 2u) {
            size_t mesh = begin_chunk(buf, 0x04040200u);
            field = begin_chunk(buf, 0x04040201u);
            append_lod(buf, i * 2u);
            if (i == 0u)
                append_lod(buf, 1u);
            end_chunk(buf, field);
            end_chunk(buf, mesh);
        }

        size_t anim = begin_chunk(buf, 0x04040300u);
        const uint8_t flags[] = {(uint8_t)(2u * i), (uint8_t)(2u * i + 1u)};
        field = begin_chunk(buf, 0x04040301u);
        append(buf, flags, sizeof flags);
        end_chunk(buf, field);
        field = begin_chunk(buf, 0x04040302u);
        for (size_t j = 0; j < 6u; ++j)
            append_f32(buf, (float)(6u * i + j) - 8.0f);
        end_chunk(buf, field);
        field = begin_chunk(buf, 0x04040303u);
        for (size_t j = 0; j < 18u; ++j)
            append_f32(buf, (float)(18u * i + j) * 0.25f);
        end_chunk(buf, field);
        end_chunk(buf, anim);
        end_chunk(buf, obj);
    }
    end_chunk(buf, scene);
    end_chunk(buf, root);
}

static int test_cvr_round_trip(void)
{
    static const smac_cvr_voxel expected[] = {
        {-1, 0, 0, 0x320, 19, 0}, {1, 0, 0, 0x322, 21, 0},
        {0, 0, 0, 0x7ff, 255, 0}, {0, -1, 0, 0x100, 42, 0},
        {-1, 0, 0, 0x055, 43, 0}
    };
    byte_buffer buf = {0};
    smac_cvr cvr = {0};
    int result = 1;

    build_synth_cvr(&buf, 0x4121999au, 1, 1);
    CHECK(!buf.failed);
    CHECK(smac_cvr_parse(buf.data, buf.len, &cvr) == SMAC_CVR_OK);
    memset(buf.data, 0xa5, buf.len);
    CHECK(fabsf(cvr.version - 10.1f) < 0.000001f);
    CHECK(strcmp(cvr.source_name, "test_src") == 0);
    CHECK(strcmp(cvr.scene_name, "test_scene") == 0);
    CHECK(strcmp(cvr.palette.name, "test_pal") == 0);
    CHECK(cvr.palette.start_index == 10u && cvr.palette.color_count == 245u);
    for (size_t i = 0; i < sizeof cvr.palette.rgb; ++i)
        CHECK(cvr.palette.rgb[i] == (uint8_t)(i * 3u));
    CHECK(cvr.palette.has_highcolor_shade && cvr.palette.highcolor_shade != NULL);
    CHECK(cvr.palette.highcolor_header[0] == 236u && cvr.palette.highcolor_header[1] == 2u);
    for (size_t i = 0; i < sizeof cvr.palette.shade_index; ++i) {
        CHECK(cvr.palette.shade_index[i] == (uint8_t)(i * 5u));
        CHECK(cvr.palette.highcolor_shade[i] == (uint16_t)(0x1234u + i * 7u));
    }

    CHECK(cvr.object_count == 3u && cvr.objects != NULL);
    CHECK(cvr.frame_count == 2u && cvr.frame_count_total == 6u && cvr.frames != NULL);
    const uint32_t lod_offsets[] = {0u, 2u, 3u}, lod_counts[] = {2u, 1u, 0u};
    for (size_t i = 0; i < cvr.object_count; ++i) {
        const smac_cvr_object *obj = &cvr.objects[i];
        CHECK(strcmp(obj->name, names[i]) == 0);
        CHECK(smac_cvr_find_object(&cvr, names[i]) == obj);
        CHECK(obj->lod_offset == lod_offsets[i] && obj->lod_count == lod_counts[i]);
        CHECK(obj->frame_offset == 2u * i);
        for (uint32_t j = 0; j < cvr.frame_count; ++j) {
            size_t index = 2u * i + j;
            const smac_cvr_frame *frame = smac_cvr_object_frame(&cvr, obj, j);
            CHECK(frame == &cvr.frames[index] && frame->flags == index);
            for (size_t a = 0; a < 3u; ++a)
                CHECK(frame->translation[a] == (float)(3u * index + a) - 8.0f);
            for (size_t a = 0; a < 9u; ++a)
                CHECK(frame->matrix[a] == (float)(9u * index + a) * 0.25f);
        }
    }
    CHECK(smac_cvr_find_object(&cvr, "missing") == NULL);
    CHECK(smac_cvr_find_object(NULL, names[0]) == NULL);
    CHECK(smac_cvr_find_object(&cvr, NULL) == NULL);
    smac_cvr_object copied = cvr.objects[0];
    CHECK(smac_cvr_object_frame(&cvr, &copied, 0u) == NULL);
    CHECK(smac_cvr_object_frame(&cvr, cvr.objects, cvr.frame_count) == NULL);
    CHECK(smac_cvr_object_frame(&cvr, NULL, 0u) == NULL);
    CHECK(smac_cvr_object_frame(NULL, cvr.objects, 0u) == NULL);

    CHECK(cvr.lod_count == 3u && cvr.lods != NULL);
    const uint32_t voxel_offsets[] = {0u, 2u, 3u}, voxel_counts[] = {2u, 1u, 2u};
    for (size_t i = 0; i < cvr.lod_count; ++i) {
        const smac_cvr_lod *lod = &cvr.lods[i];
        CHECK(lod->flags == lod_headers[i].flags && lod->voxel_scale == lod_headers[i].scale);
        CHECK(memcmp(lod->dims, lod_headers[i].dims, sizeof lod->dims) == 0);
        CHECK(memcmp(lod->min_pos, lod_headers[i].min, sizeof lod->min_pos) == 0);
        CHECK(lod->subblock_count == (i == 0u ? 2u : 0u));
        CHECK(lod->voxel_offset == voxel_offsets[i] && lod->voxel_count == voxel_counts[i]);
    }
    CHECK(cvr.voxel_count == sizeof expected / sizeof expected[0] && cvr.voxels != NULL);
    for (size_t i = 0; i < cvr.voxel_count; ++i) {
        const smac_cvr_voxel *voxel = &cvr.voxels[i];
        CHECK(voxel->x == expected[i].x && voxel->y == expected[i].y && voxel->z == expected[i].z);
        CHECK(voxel->normal_index == expected[i].normal_index && voxel->color_index == expected[i].color_index);
        CHECK(voxel->reserved == 0u);
    }

    buf.len = 0u;
    build_synth_cvr(&buf, 0x41200000u, 0, 0);
    CHECK(!buf.failed);
    CHECK(smac_cvr_parse(buf.data, buf.len, &cvr) == SMAC_CVR_OK);
    CHECK(cvr.version == 10.0f && cvr.object_count == 3u);
    CHECK(cvr.lod_count == 0u && cvr.lods == NULL);
    CHECK(cvr.voxel_count == 0u && cvr.voxels == NULL);
    CHECK(!cvr.palette.has_highcolor_shade && cvr.palette.highcolor_shade == NULL);
    result = 0;

cleanup:
    smac_cvr_free(&cvr);
    free(buf.data);
    return result;
}

static int expect_invalid(const uint8_t *data, size_t len, smac_cvr *preserved)
{
    unsigned char before[sizeof *preserved];
    memcpy(before, preserved, sizeof before);
    int status = smac_cvr_parse(data, len, preserved);
    int unchanged = memcmp(before, preserved, sizeof before) == 0;
    return status == SMAC_CVR_ERR_INVALID && unchanged;
}

static uint32_t get_le32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static size_t scan_chunks(const uint8_t *data, size_t len, uint32_t target_id,
                          size_t *nth)
{
    for (size_t offset = 0u; len - offset >= 8u;) {
        uint32_t id = get_le32(data + offset);
        size_t size = get_le32(data + offset + 4u);
        if (size < 8u || size > len - offset)
            break;
        if (id == target_id) {
            if (*nth == 0u)
                return offset;
            --*nth;
        }
        switch (id) {
        case 0x03000000u:
        case 0x04000000u:
        case 0x04040000u:
        case 0x04040200u:
        case 0x04040300u: {
            size_t child = scan_chunks(data + offset + 8u, size - 8u, target_id, nth);
            if (child != SIZE_MAX)
                return offset + 8u + child;
            break;
        }
        default:
            break;
        }
        offset += size;
    }
    return SIZE_MAX;
}

static size_t find_chunk_offset(const uint8_t *data, size_t len, uint32_t target_id,
                                size_t nth)
{
    if (len < 8u)
        return SIZE_MAX;
    size_t offset = scan_chunks(data + 8u, len - 8u, target_id, &nth);
    return offset == SIZE_MAX ? SIZE_MAX : offset + 8u;
}

static int test_cvr_invalid(void)
{
    byte_buffer valid = {0};
    byte_buffer buf = {0};
    uint8_t *bad = NULL;
    smac_cvr preserved = {0};
    int result = 1;

    build_synth_cvr(&valid, 0x4121999au, 1, 1);
    CHECK(!valid.failed);
    CHECK(smac_cvr_parse(valid.data, valid.len, &preserved) == SMAC_CVR_OK);
    CHECK(expect_invalid(NULL, valid.len, &preserved));
    CHECK(smac_cvr_parse(valid.data, valid.len, NULL) == SMAC_CVR_ERR_INVALID);
    CHECK(expect_invalid(valid.data, 0u, &preserved));
    CHECK(expect_invalid(valid.data, 7u, &preserved));
    CHECK(expect_invalid(valid.data, SMAC_CVR_MAX_FILE_BYTES + 1u, &preserved));
    CHECK(expect_invalid(valid.data, valid.len - 1u, &preserved));

    bad = malloc(valid.len + 8u);
    CHECK(bad != NULL);
    memcpy(bad, valid.data, valid.len);
    bad[valid.len] = 0u;
    CHECK(expect_invalid(bad, valid.len + 1u, &preserved));
    memcpy(bad, "CVR1", 4u);
    CHECK(expect_invalid(bad, valid.len, &preserved));
    memcpy(bad, valid.data, valid.len);
    put_le32(bad + 4u, (uint32_t)(valid.len - 1u));
    CHECK(expect_invalid(bad, valid.len, &preserved));

    const struct {
        uint32_t id;
        size_t offset, width;
        uint32_t value;
    } chunk_mutations[] = {
        {0x01000000u, 8u, 4u, 0x41220000u}, /* Version */
        {0x02000000u, 8u, 1u, 0x1fu},       /* Source name */
        {0x01010000u, 8u, 1u, 0x1fu},       /* Palette name */
        {0x04010000u, 8u, 1u, 0x1fu},       /* Scene name */
        {0x04040100u, 8u, 1u, 0x1fu},       /* Object name */
        {0x01020000u, 9u, 1u, 0u},          /* Empty palette range */
        {0x01020000u, 8u, 2u, 20u | (237u << 8u)},
        {0x01020000u, 4u, 4u, 8u},          /* Color table length */
        {0x01030000u, 4u, 4u, 8u},          /* Highcolor table length */
        {0x04020000u, 8u, 4u, 0u},          /* Object count */
        {0x04030000u, 8u, 4u, 0u},          /* Frame count */
        {0x04020000u, 8u, 4u, 2u},          /* Trailing object */
        {0x04040000u, 0u, 4u, 0xffffffffu}, /* Unknown scene child */
        {0x04040302u, 8u, 4u, 0x7fc00000u}, /* NaN translation */
        {0x04040303u, 8u, 4u, 0x7fc00000u}, /* NaN matrix */
        {0x04040303u, 8u, 4u, 0x7f800000u}, /* Infinite matrix */
        {0x04040301u, 0u, 4u, 0xffffffffu}   /* Unknown animation child */
    };
    for (size_t i = 0; i < sizeof chunk_mutations / sizeof chunk_mutations[0]; ++i) {
        size_t chunk = find_chunk_offset(valid.data, valid.len, chunk_mutations[i].id, 0u);
        CHECK(chunk != SIZE_MAX);
        size_t offset = chunk + chunk_mutations[i].offset;
        CHECK(offset + chunk_mutations[i].width <= valid.len);
        memcpy(bad, valid.data, valid.len);
        uint8_t bytes[4];
        put_le32(bytes, chunk_mutations[i].value);
        memcpy(bad + offset, bytes, chunk_mutations[i].width);
        int rejected = expect_invalid(bad, valid.len, &preserved);
        if (!rejected)
            fprintf(stderr, "CVR chunk mutation %zu (0x%08lx) failed\n",
                    i, (unsigned long)chunk_mutations[i].id);
        CHECK(rejected);
    }

    /* Insert an empty unknown child after the highcolor chunk. */
    size_t palette = find_chunk_offset(valid.data, valid.len, 0x03000000u, 0u);
    CHECK(palette != SIZE_MAX);
    uint32_t palette_size = get_le32(valid.data + palette + 4u);
    size_t palette_end = palette + palette_size;
    memcpy(bad, valid.data, palette_end);
    put_le32(bad + palette_end, 0xffffffffu);
    put_le32(bad + palette_end + 4u, 8u);
    memcpy(bad + palette_end + 8u, valid.data + palette_end, valid.len - palette_end);
    put_le32(bad + palette + 4u, palette_size + 8u);
    put_le32(bad + 4u, (uint32_t)(valid.len + 8u));
    CHECK(expect_invalid(bad, valid.len + 8u, &preserved));

    size_t scene = find_chunk_offset(valid.data, valid.len, 0x04000000u, 0u);
    CHECK(scene != SIZE_MAX);
    size_t lod[3];
    for (size_t i = 0; i < 2u; ++i) {
        size_t obj = find_chunk_offset(valid.data, valid.len, 0x04040000u, i);
        size_t mesh = find_chunk_offset(valid.data, valid.len, 0x04040200u, i);
        size_t model = find_chunk_offset(valid.data, valid.len, 0x04040201u, i);
        CHECK(obj != SIZE_MAX && mesh != SIZE_MAX && model != SIZE_MAX);
        lod[2u * i] = model + 8u;

        /* Remove the LOD payload and keep all enclosing lengths consistent. */
        uint32_t removed = get_le32(valid.data + model + 4u) - 8u;
        size_t end = model + 8u + removed;
        memcpy(bad, valid.data, model + 8u);
        memcpy(bad + model + 8u, valid.data + end, valid.len - end);
        put_le32(bad + model + 4u, 8u);
        const size_t parents[] = {mesh, obj, scene, 0u};
        for (size_t j = 0; j < sizeof parents / sizeof parents[0]; ++j) {
            size_t size_offset = parents[j] + 4u;
            put_le32(bad + size_offset, get_le32(valid.data + size_offset) - removed);
        }
        CHECK(expect_invalid(bad, valid.len - removed, &preserved));
    }

    enum { LOD_HEADER_SIZE = 42, SUBBLOCK_HEADER_SIZE = 32, VOXEL_SIZE = 3 };
    lod[1] = lod[0] + get_le32(valid.data + lod[0] + 12u);
    size_t subblock = lod[0] + LOD_HEADER_SIZE;
    size_t subblock_voxel = subblock + SUBBLOCK_HEADER_SIZE;
    size_t sentinel_run = lod[1] + LOD_HEADER_SIZE;
    size_t single_run = lod[2] + LOD_HEADER_SIZE;
    const struct {
        size_t offset, width;
        uint32_t value;
    } geometry_mutations[] = {
        {lod[0], 4u, lod_headers[0].flags | 0x04u}, /* Unknown flag */
        {lod[0] + 8u, 4u, 0u},                    /* Zero scale */
        {lod[2] + 8u, 4u, 0x7fc00000u},           /* NaN scale */
        {lod[0] + 16u, 4u, lod_headers[0].size},   /* lod_sz_m1 */
        {lod[0], 4u, lod_headers[0].flags ^ SMAC_CVR_LOD_HAS_NEXT},
        {lod[1], 4u, lod_headers[1].flags ^ SMAC_CVR_LOD_HAS_NEXT},
        {lod[1] + lod_headers[1].size - 1u, 1u, 1u}, /* LOD tail */
        {lod[2] + 20u, 2u, 0u},                     /* dims[0] */
        {single_run, 1u, 0xd8u},                    /* Invalid opcode */
        {single_run + VOXEL_SIZE, 1u, 0xd0u},        /* Unflagged sentinel */
        {sentinel_run, 1u, 0xd0u},                  /* Early sentinel */
        {sentinel_run + VOXEL_SIZE, 1u, 4u << 3u},   /* Missing sentinel */
        {single_run, 1u, 0u},                      /* Step below LOD y minimum */
        {subblock_voxel, 1u, 21u << 3u},            /* Step beyond local x extent */
        {subblock, 2u, 0xfffdu},                   /* Center x = -3; emitted x below LOD min */
        {subblock + 28u, 4u, 1u},                  /* Reserved field */
        {subblock + 24u, 4u, 3u},                  /* Subblock record count */
        {lod[0] + 38u, 4u, 3u}                     /* Subblocked LOD voxel count */
    };
    for (size_t i = 0; i < sizeof geometry_mutations / sizeof geometry_mutations[0]; ++i) {
        size_t offset = geometry_mutations[i].offset;
        CHECK(offset + geometry_mutations[i].width <= valid.len);
        memcpy(bad, valid.data, valid.len);
        uint8_t bytes[4];
        put_le32(bytes, geometry_mutations[i].value);
        memcpy(bad + offset, bytes, geometry_mutations[i].width);
        int rejected = expect_invalid(bad, valid.len, &preserved);
        if (!rejected)
            fprintf(stderr, "CVR geometry mutation %zu (offset %zu) failed\n", i, offset);
        CHECK(rejected);
    }

    build_synth_cvr(&buf, 0x4121999au, 0, 1);
    CHECK(!buf.failed);
    size_t model = find_chunk_offset(buf.data, buf.len, 0x04040201u, 1u);
    CHECK(model != SIZE_MAX);
    uint8_t *header = buf.data + model + 8u;
    memcpy(header + 20u, (const uint8_t[]){20u, 0u}, 2u);
    memcpy(header + 26u, (const uint8_t[]){0xf8u, 0x7fu}, 2u); /* 32760 */
    memcpy(header + 32u, (const uint8_t[]){0xfeu, 0x7fu}, 2u); /* 32766 */
    uint8_t *record = header + LOD_HEADER_SIZE;
    record[0] = (uint8_t)((21u << 3u) | (record[0] & 7u)); /* Step +1 on x. */
    CHECK(smac_cvr_parse(buf.data, buf.len, &preserved) == SMAC_CVR_OK);
    const smac_cvr_lod *single_lod = &preserved.lods[preserved.objects[1].lod_offset];
    CHECK(preserved.voxels[single_lod->voxel_offset].x == INT16_MAX);

    header[32u] = 0xffu; /* 32767 */
    CHECK(smac_cvr_parse(buf.data, buf.len, &preserved) == SMAC_CVR_ERR_INVALID);
    result = 0;

cleanup:
    smac_cvr_free(&preserved);
    free(bad);
    free(valid.data);
    free(buf.data);
    return result;
}

static int test_cvr_owner(void)
{
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    if (owner_dir == NULL || *owner_dir == '\0')
        return 0;

    smac_vfs *vfs = smac_vfs_open(owner_dir, NULL);
    smac_cvr cvr = {0};
    uint8_t *data = NULL;
    const char *path = NULL;
    size_t files = 0u, v100 = 0u, v101 = 0u, highcolor = 0u, zero_lod_files = 0u;
    size_t objects = 0u, mesh_objects = 0u, dummy_objects = 0u;
    size_t lods = 0u, subblocks = 0u, frames_sum = 0u, obj_frames = 0u;
    uint64_t emitted_voxels = 0u, lod0_voxels = 0u;
    int result = 1;

    CHECK(vfs != NULL);
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        path = smac_vfs_entry_path(vfs, i);
        CHECK(path != NULL);
        size_t path_len = strlen(path);
        if (!(strchr(path, '/') == NULL && path_len > 4u &&
              smac_txt_ieq(path + path_len - 4u, ".cvr")))
            continue;

        size_t len;
        CHECK(smac_vfs_read_file(vfs, path, SMAC_CVR_MAX_FILE_BYTES, &data, &len) == 0);
        CHECK(smac_cvr_parse(data, len, &cvr) == SMAC_CVR_OK);
        free(data);
        data = NULL;

        ++files;
        v100 += cvr.version == 10.0f;
        v101 += cvr.version == 10.1f;
        highcolor += cvr.palette.has_highcolor_shade != 0;
        zero_lod_files += cvr.lod_count == 0u;
        objects += cvr.object_count;
        lods += cvr.lod_count;
        emitted_voxels += cvr.voxel_count;
        frames_sum += cvr.frame_count;
        obj_frames += cvr.frame_count_total;

        for (size_t j = 0; j < cvr.object_count; ++j) {
            const smac_cvr_object *obj = &cvr.objects[j];
            CHECK(smac_cvr_object_frame(&cvr, obj, 0u) != NULL);
            CHECK(smac_cvr_object_frame(&cvr, obj, cvr.frame_count - 1u) != NULL);
            if (obj->lod_count == 0u) {
                ++dummy_objects;
            } else {
                ++mesh_objects;
                CHECK(obj->lod_offset < cvr.lod_count);
                lod0_voxels += cvr.lods[obj->lod_offset].voxel_count;
            }
        }

        size_t checked_voxels = 0u;
        for (size_t j = 0; j < cvr.lod_count; ++j) {
            const smac_cvr_lod *lod = &cvr.lods[j];
            subblocks += lod->subblock_count;
            CHECK(lod->voxel_offset == checked_voxels);
            CHECK(lod->voxel_count <= cvr.voxel_count - checked_voxels);
            for (size_t k = 0; k < lod->voxel_count; ++k) {
                const smac_cvr_voxel *voxel = &cvr.voxels[lod->voxel_offset + k];
                const int32_t pos[] = {voxel->x, voxel->y, voxel->z};
                CHECK(voxel->normal_index <= 2047u);
                for (size_t a = 0; a < 3u; ++a) {
                    CHECK(pos[a] >= lod->min_pos[a]);
                    CHECK(pos[a] < (int32_t)lod->min_pos[a] + lod->dims[a]);
                }
            }
            checked_voxels += lod->voxel_count;
        }
        CHECK(checked_voxels == cvr.voxel_count);
        smac_cvr_free(&cvr);
    }

    path = NULL;
    CHECK(files == 140u && v100 == 38u && v101 == 102u);
    CHECK(highcolor == 39u && zero_lod_files == 11u);
    CHECK(objects == 536u && mesh_objects == 440u && dummy_objects == 96u);
    CHECK(lods == 448u && subblocks == 562u);
    CHECK(emitted_voxels == UINT64_C(3629776));
    CHECK(lod0_voxels == UINT64_C(3624320));
    CHECK(frames_sum == 987u && obj_frames == 7672u);
    result = 0;

cleanup:
    if (result != 0 && path != NULL)
        fprintf(stderr, "CVR owner entry failed: %s\n", path);
    smac_cvr_free(&cvr);
    free(data);
    smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    smac_cvr preserved = {0};
    int failed = test_cvr_round_trip();
    if (!expect_invalid(NULL, 8u, &preserved)) {
        fprintf(stderr, "CVR NULL input failed with an empty output object\n");
        failed = 1;
    }
    smac_cvr_free(&preserved);
    failed |= test_cvr_invalid();
    failed |= test_cvr_owner();
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
