/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/fmt.h"
#include "fmt/txt.h"
#include "fmt/wav.h"
#include "vfs/vfs.h"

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

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)read_u16(p) | ((uint32_t)read_u16(p + 2u) << 16);
}

static int32_t read_pcm16(const uint8_t *p)
{
    int32_t value = read_u16(p);

    return value > INT16_MAX ? value - INT32_C(65536) : value;
}

static int find_wav_raw_spec(const uint8_t *buf, size_t len, uint16_t *out_ch,
                             uint32_t *out_rate, uint16_t *out_bits,
                             uint16_t *out_align, size_t *out_data_off,
                             size_t *out_data_size)
{
    const uint8_t *fmt = NULL;
    size_t data_off = 0;
    size_t data_size = 0;
    size_t pos = 12u;

    if (len < pos || memcmp(buf, "RIFF", 4u) != 0 ||
        memcmp(buf + 8u, "WAVE", 4u) != 0 || read_u32(buf + 4u) != len - 8u)
        return -1;

    while (pos < len) {
        const uint8_t *chunk = buf + pos;
        uint32_t size;

        if (len - pos < 8u)
            return -1;
        size = read_u32(chunk + 4u);
        pos += 8u;
        if (size > len - pos || (size == len - pos && size % 2u != 0u))
            return -1;

        if (memcmp(chunk, "fmt ", 4u) == 0) {
            if (fmt != NULL || size < 16u || read_u16(buf + pos) != 1u)
                return -1;
            fmt = buf + pos;
        } else if (memcmp(chunk, "data", 4u) == 0) {
            if (data_off != 0u)
                return -1;
            data_off = pos;
            data_size = size;
        }
        pos += (size_t)size + size % 2u;
    }

    if (fmt == NULL || data_off == 0u)
        return -1;
    *out_ch = read_u16(fmt + 2u);
    *out_rate = read_u32(fmt + 4u);
    *out_align = read_u16(fmt + 12u);
    *out_bits = read_u16(fmt + 14u);
    *out_data_off = data_off;
    *out_data_size = data_size;
    return 0;
}

static void put_u16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *dst, uint32_t value)
{
    put_u16(dst, (uint16_t)value);
    put_u16(dst + 2, (uint16_t)(value >> 16));
}

/* The caller supplies space for the headers, payload, and pad bytes. */
static size_t build_pcm_wav(uint8_t *buf, uint32_t rate, uint16_t channels,
                            uint16_t bits, const uint8_t *pcm, size_t pcm_len,
                            int with_list)
{
    uint16_t align = (uint16_t)(channels * (bits / 8u));
    size_t pos = 36u;

    memcpy(buf, "RIFF", 4u);
    memcpy(buf + 8, "WAVEfmt ", 8u);
    put_u32(buf + 16, 16u);
    put_u16(buf + 20, 1u);
    put_u16(buf + 22, channels);
    put_u32(buf + 24, rate);
    put_u32(buf + 28, rate * align);
    put_u16(buf + 32, align);
    put_u16(buf + 34, bits);

    if (with_list) {
        memcpy(buf + pos, "LIST", 4u);
        put_u32(buf + pos + 4, 16u);
        memcpy(buf + pos + 8, "INFOINAM", 8u);
        put_u32(buf + pos + 16, 3u);
        memcpy(buf + pos + 20, "abc", 3u);
        buf[pos + 23] = 0u;
        pos += 24u;
    }

    memcpy(buf + pos, "data", 4u);
    put_u32(buf + pos + 4, (uint32_t)pcm_len);
    memcpy(buf + pos + 8, pcm, pcm_len);
    pos += 8u + pcm_len;
    if (pcm_len % 2u != 0u)
        buf[pos++] = 0;
    put_u32(buf + 4, (uint32_t)(pos - 8u));
    return pos;
}

/* Insert the extension bytes (or one byte and its pad) after the PCM fmt body. */
static size_t extend_pcm_fmt(uint8_t *buf, size_t len, uint32_t fmt_size,
                             uint16_t cb_size)
{
    memmove(buf + 38u, buf + 36u, len - 36u);
    put_u32(buf + 16u, fmt_size);
    put_u16(buf + 36u, cb_size);
    len += 2u;
    put_u32(buf + 4u, (uint32_t)(len - 8u));
    return len;
}

static int test_wav_round_trip(void)
{
    const uint8_t mono16[] = {0x00, 0x80, 0x00, 0x00, 0xff, 0x7f};
    const uint8_t stereo16[] = {0x01, 0x00, 0xfe, 0xff, 0xfd, 0xff, 0x04, 0x00};
    const uint8_t mono8[] = {0, 128, 255};
    const int16_t *samples;
    uint8_t buf[96];
    smac_wav mono = {0};
    smac_wav wav = {0};
    int result = 1;
    size_t len = build_pcm_wav(buf, 22050u, 1u, 16u, mono16, sizeof mono16, 1);

    CHECK(smac_wav_decode(buf, len, &mono) == 0);
    CHECK(mono.sample_rate == 22050u && mono.channels == 1u);
    CHECK(mono.bits_per_sample == 16u && mono.frame_count == 3u);
    CHECK(mono.samples != NULL);
    CHECK(mono.samples[0] == INT16_MIN && mono.samples[1] == 0);
    CHECK(mono.samples[2] == INT16_MAX);

    len = build_pcm_wav(buf, 44100u, 2u, 16u, stereo16, sizeof stereo16, 0);
    CHECK(smac_wav_decode(buf, len, &wav) == 0);
    CHECK(wav.sample_rate == 44100u && wav.channels == 2u);
    CHECK(wav.bits_per_sample == 16u && wav.frame_count == 2u);
    CHECK(wav.samples != NULL);
    CHECK(wav.samples[0] == 1 && wav.samples[1] == -2);
    CHECK(wav.samples[2] == -3 && wav.samples[3] == 4);

    len = build_pcm_wav(buf, 22050u, 1u, 8u, mono8, sizeof mono8, 0);
    CHECK(smac_wav_decode(buf, len, &wav) == 0);
    CHECK(wav.sample_rate == 22050u && wav.channels == 1u);
    CHECK(wav.bits_per_sample == 8u && wav.frame_count == 3u);
    CHECK(wav.samples != NULL);
    CHECK(wav.samples[0] == INT16_MIN && wav.samples[1] == 0);
    CHECK(wav.samples[2] == 32512);

    samples = wav.samples;
    buf[0] = 'X';
    CHECK(smac_wav_decode(buf, len, &wav) != 0);
    CHECK(wav.sample_rate == 22050u && wav.channels == 1u);
    CHECK(wav.bits_per_sample == 8u && wav.frame_count == 3u);
    CHECK(wav.samples == samples);
    CHECK(wav.samples[0] == INT16_MIN && wav.samples[1] == 0);
    CHECK(wav.samples[2] == 32512);

    len = build_pcm_wav(buf, 22050u, 1u, 8u, mono8, sizeof mono8, 0);
    len = extend_pcm_fmt(buf, len, 18u, 0u);
    CHECK(smac_wav_decode(buf, len, &wav) == 0);
    CHECK(wav.sample_rate == 22050u && wav.channels == 1u);
    CHECK(wav.bits_per_sample == 8u && wav.frame_count == 3u);
    CHECK(wav.samples != NULL);
    CHECK(wav.samples[0] == INT16_MIN && wav.samples[1] == 0);
    CHECK(wav.samples[2] == 32512);
    result = 0;

cleanup:
    smac_wav_free(&wav);
    smac_wav_free(&mono);
    return result;
}

/* The caller supplies at least 46u + 12u * depth bytes. */
static size_t build_nested_list_wav(uint8_t *dst, size_t depth)
{
    const uint8_t pcm[] = {0, 0};
    size_t len = build_pcm_wav(dst, 22050u, 1u, 16u, pcm, sizeof pcm, 0);
    size_t pos = 36u;

    memmove(dst + pos + 12u * depth, dst + pos, len - pos);
    for (size_t k = 0; k < depth; ++k) {
        memcpy(dst + pos, "LIST", 4u);
        put_u32(dst + pos + 4u, (uint32_t)(4u + 12u * (depth - 1u - k)));
        memcpy(dst + pos + 8u, "INFO", 4u);
        pos += 12u;
    }
    pos += len - 36u;
    put_u32(dst + 4u, (uint32_t)(pos - 8u));
    return pos;
}

static int test_wav_invalid(void)
{
    static const struct {
        size_t offset;
        uint8_t value;
    } corruptions[] = {
        {0u, 'X'},  /* RIFF */
        {8u, 'X'},  /* WAVE */
        {4u, 37u},  /* RIFF size minus one */
        {4u, 39u},  /* RIFF size plus one */
        {20u, 3u},  /* IEEE float format */
        {22u, 0u},  /* No channels */
        {22u, 3u},  /* Three channels */
        {34u, 24u}, /* Unsupported bit depth */
        {32u, 1u},  /* Block alignment */
        {28u, 0u},  /* Byte rate */
        {16u, 15u}, /* Short fmt chunk, with its sixteenth byte as pad */
        {12u, 'J'}, /* Missing fmt chunk */
        {36u, 'J'}, /* Missing data chunk */
        {40u, 4u},  /* Data chunk exceeds buffer */
    };
    const uint8_t pcm[] = {0, 0, 0};
    uint8_t buf[128];
    uint8_t dummy = 0;
    smac_wav wav = {0};
    int result = 1;
    size_t len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);

    CHECK(smac_wav_decode(NULL, len, &wav) != 0);
    CHECK(smac_wav_decode(buf, len, NULL) != 0);
    CHECK(smac_wav_decode(&dummy, SMAC_WAV_MAX_FILE_BYTES + 1u, &wav) != 0);
    CHECK(smac_wav_decode(buf, 43u, &wav) != 0);

    for (size_t i = 0; i < sizeof corruptions / sizeof corruptions[0]; ++i) {
        size_t offset = corruptions[i].offset;
        uint8_t saved = buf[offset];

        buf[offset] = corruptions[i].value;
        if (smac_wav_decode(buf, len, &wav) == 0) {
            fprintf(stderr, "Accepted WAV mutation at byte %zu with value %u\n",
                    offset, (unsigned)corruptions[i].value);
            goto cleanup;
        }
        buf[offset] = saved;
    }

    buf[len] = 0xff;
    CHECK(smac_wav_decode(buf, len + 1u, &wav) != 0);

    memcpy(buf + len, "JUNK", 4u);
    put_u32(buf + 4, (uint32_t)(len + 4u - 8u));
    CHECK(smac_wav_decode(buf, len + 4u, &wav) != 0);

    memcpy(buf + len, buf + 12, 24u);
    put_u32(buf + 4, (uint32_t)(len + 24u - 8u));
    CHECK(smac_wav_decode(buf, len + 24u, &wav) != 0);

    memcpy(buf + len, buf + 36, 10u);
    put_u32(buf + 4, (uint32_t)(len + 10u - 8u));
    CHECK(smac_wav_decode(buf, len + 10u, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);
    len = extend_pcm_fmt(buf, len, 17u, 0u);
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    put_u32(buf + 16u, 18u);
    put_u16(buf + 36u, 1u);
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    {
        uint8_t swapped[46];

        len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);
        CHECK(len == sizeof swapped);
        memcpy(swapped, buf, 12u);
        memcpy(swapped + 12u, buf + 36u, 10u);
        memcpy(swapped + 22u, buf + 12u, 24u);
        CHECK(smac_wav_decode(swapped, sizeof swapped, &wav) != 0);
    }

    len = build_pcm_wav(buf, 8000u, 1u, 16u, pcm, 2u, 0);
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 0u, 0);
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 3u, 0);
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 8u, pcm, 3u, 0);
    buf[len - 1u] = 1u;
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);
    memcpy(buf + len, "LIST", 4u);
    put_u32(buf + len + 4u, 2u);
    buf[len + 8u] = 0u;
    buf[len + 9u] = 0u;
    put_u32(buf + 4u, (uint32_t)(len + 10u - 8u));
    CHECK(smac_wav_decode(buf, len + 10u, &wav) != 0);

    memcpy(buf + len, "LIST", 4u);
    put_u32(buf + len + 4u, 4u);
    memcpy(buf + len + 8u, "wavl", 4u);
    put_u32(buf + 4u, (uint32_t)(len + 12u - 8u));
    CHECK(smac_wav_decode(buf, len + 12u, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);
    memcpy(buf + len, "LIST", 4u);
    put_u32(buf + len + 4u, 5u);
    memcpy(buf + len + 8u, "INFOx", 5u);
    buf[len + 13u] = 0u;
    put_u32(buf + 4u, (uint32_t)(len + 14u - 8u));
    CHECK(smac_wav_decode(buf, len + 14u, &wav) != 0);

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 1);
    buf[36u + 23u] = 1u;
    CHECK(smac_wav_decode(buf, len, &wav) != 0);

    {
        uint8_t deep[1024];
        _Static_assert(46u + 12u * (SMAC_WAV_MAX_LIST_DEPTH + 1u) <= sizeof deep,
                       "nested WAV fixtures must fit in deep");
        size_t deep_len = build_nested_list_wav(deep, SMAC_WAV_MAX_LIST_DEPTH);
        smac_wav deep_wav = {0};

        CHECK(deep_len <= sizeof deep);
        CHECK(smac_wav_decode(deep, deep_len, &deep_wav) == 0);
        smac_wav_free(&deep_wav);

        deep_len = build_nested_list_wav(deep, SMAC_WAV_MAX_LIST_DEPTH + 1u);
        CHECK(deep_len <= sizeof deep);
        CHECK(smac_wav_decode(deep, deep_len, &wav) != 0);
    }

    len = build_pcm_wav(buf, 22050u, 1u, 16u, pcm, 2u, 0);
    memcpy(buf + len, "RIFF", 4u);
    put_u32(buf + len + 4u, 2u);
    buf[len + 8u] = 0u;
    buf[len + 9u] = 0u;
    put_u32(buf + 4u, (uint32_t)(len + 10u - 8u));
    CHECK(smac_wav_decode(buf, len + 10u, &wav) != 0);

    memcpy(buf + len, "LIST", 4u);
    put_u32(buf + len + 4u, 14u);
    memcpy(buf + len + 8u, "INFORIFF", 8u);
    put_u32(buf + len + 16u, 2u);
    buf[len + 20u] = 0u;
    buf[len + 21u] = 0u;
    put_u32(buf + 4u, (uint32_t)(len + 22u - 8u));
    CHECK(smac_wav_decode(buf, len + 22u, &wav) != 0);

    result = 0;

cleanup:
    smac_wav_free(&wav);
    return result;
}

static int test_wav_owner(void)
{
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    const char *component = smac_fmt_component();
    smac_vfs *vfs = NULL;
    uint8_t *data = NULL;
    smac_wav wav = {0};
    size_t total = 0;
    size_t mono_22k = 0;
    size_t mono_44k = 0;
    size_t stereo_22k = 0;
    uint64_t total_frames = 0;
    int result = 1;

    CHECK(component != NULL && strcmp(component, "fmt") == 0);
    if (owner_dir == NULL || *owner_dir == '\0') {
        result = 0;
        goto cleanup;
    }

    vfs = smac_vfs_open(owner_dir, NULL);
    CHECK(vfs != NULL);
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        size_t path_len;
        size_t len = 0;
        uint16_t raw_ch, raw_bits, raw_align;
        uint32_t raw_rate;
        size_t raw_data_off, raw_data_size;

        CHECK(path != NULL);
        path_len = strlen(path);
        if (path_len < 7u ||
            !((path[0] == 'f' || path[0] == 'F') &&
              (path[1] == 'x' || path[1] == 'X') && path[2] == '/') ||
            strchr(path + 3u, '/') != NULL ||
            !smac_txt_ieq(path + path_len - 4u, ".wav"))
            continue;

        if (smac_vfs_read_file(vfs, path, SMAC_WAV_MAX_FILE_BYTES, &data, &len) != 0 ||
            smac_wav_decode(data, len, &wav) != 0) {
            fprintf(stderr, "Could not read or decode WAV entry %s\n", path);
            goto cleanup;
        }
        CHECK(find_wav_raw_spec(data, len, &raw_ch, &raw_rate, &raw_bits,
                                &raw_align, &raw_data_off, &raw_data_size) == 0);
        CHECK(wav.channels == raw_ch);
        CHECK(wav.sample_rate == raw_rate);
        CHECK(wav.bits_per_sample == raw_bits && wav.bits_per_sample == 16u);
        CHECK(raw_align != 0u && raw_align == (size_t)raw_ch * 2u);
        CHECK(raw_data_size % raw_align == 0u);
        CHECK((size_t)wav.frame_count == raw_data_size / raw_align);
        CHECK(wav.frame_count > 0u && wav.samples != NULL);
        CHECK(wav.samples[0] == read_pcm16(data + raw_data_off));
        CHECK(wav.samples[(size_t)wav.frame_count * wav.channels - 1u] ==
              read_pcm16(data + raw_data_off + raw_data_size - 2u));
        ++total;
        if (wav.channels == 1u && wav.sample_rate == 22050u)
            ++mono_22k;
        else if (wav.channels == 1u && wav.sample_rate == 44100u)
            ++mono_44k;
        else if (wav.channels == 2u && wav.sample_rate == 22050u)
            ++stereo_22k;
        else
            goto cleanup;

        total_frames += (uint64_t)wav.frame_count;

        smac_wav_free(&wav);
        free(data);
        data = NULL;
    }

    CHECK(total == 354u);
    CHECK(mono_22k == 349u);
    CHECK(mono_44k == 3u);
    CHECK(stereo_22k == 2u);
    CHECK(total_frames == UINT64_C(41146346));
    result = 0;

cleanup:
    smac_wav_free(&wav);
    free(data);
    if (vfs != NULL)
        smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    int result = test_wav_round_trip();

    result |= test_wav_invalid();
    result |= test_wav_owner();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
