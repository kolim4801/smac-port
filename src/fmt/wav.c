/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/wav.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_u16le(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8u));
}

static uint32_t read_u32le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static int16_t read_i16le(const uint8_t *data)
{
    uint16_t bits = read_u16le(data);
    int16_t value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

void smac_wav_free(smac_wav *wav)
{
    if (wav != NULL) {
        free(wav->samples);
        *wav = (smac_wav){0};
    }
}

typedef struct wav_list_span {
    const uint8_t *data;
    size_t off;
    size_t size;
} wav_list_span;

static int is_riff_container_id(const uint8_t *id)
{
    return memcmp(id, "LIST", 4u) == 0 || memcmp(id, "RIFF", 4u) == 0;
}

static int validate_riff_container(const uint8_t *id, const uint8_t *body, size_t size)
{
    wav_list_span stack[SMAC_WAV_MAX_LIST_DEPTH];
    size_t sp = 1u;

    if (size < 4u || (memcmp(id, "LIST", 4u) == 0 && memcmp(body, "wavl", 4u) == 0)) {
        return -1;
    }
    stack[0] = (wav_list_span){body, 4u, size};

    while (sp > 0u) {
        wav_list_span *top = &stack[sp - 1u];
        if (top->off == top->size) {
            --sp;
            continue;
        }
        if (top->size - top->off < 8u) {
            return -1;
        }
        const uint8_t *hdr = top->data + top->off;
        uint32_t csz = read_u32le(hdr + 4u);
        size_t child_off = top->off + 8u;
        if ((size_t)csz > top->size - child_off) {
            return -1;
        }
        size_t pad = (size_t)(csz & 1u);
        if (pad > top->size - (child_off + (size_t)csz) ||
            (pad != 0u && top->data[child_off + (size_t)csz] != 0u)) {
            return -1;
        }
        const uint8_t *child_body = top->data + child_off;
        top->off = child_off + (size_t)csz + pad;

        if (is_riff_container_id(hdr)) {
            if (sp == SMAC_WAV_MAX_LIST_DEPTH || (size_t)csz < 4u ||
                (memcmp(hdr, "LIST", 4u) == 0 && memcmp(child_body, "wavl", 4u) == 0)) {
                return -1;
            }
            stack[sp++] = (wav_list_span){child_body, 4u, (size_t)csz};
        }
    }
    return 0;
}

int smac_wav_decode(const uint8_t *data, size_t len, smac_wav *out)
{
    smac_wav tmp = {0};
    int has_fmt = 0;
    int has_data = 0;
    uint16_t channels = 0u;
    uint16_t bits_per_sample = 0u;
    uint16_t block_align = 0u;
    uint32_t sample_rate = 0u;
    size_t data_off = 0u;
    size_t data_size = 0u;
    size_t off = 12u;

    if (data == NULL || out == NULL || len < 44u ||
        len > SMAC_WAV_MAX_FILE_BYTES) {
        return -1;
    }
    if (memcmp(data, "RIFF", 4u) != 0 || memcmp(data + 8u, "WAVE", 4u) != 0) {
        return -1;
    }
    uint32_t riff_size = read_u32le(data + 4u);
    if ((uint64_t)riff_size + 8u != (uint64_t)len) {
        return -1;
    }

    while (off < len) {
        if (len - off < 8u) {
            return -1;
        }
        uint32_t csz = read_u32le(data + off + 4u);
        size_t chunk_off = off + 8u;
        if ((size_t)csz > len - chunk_off) {
            return -1;
        }
        size_t pad = (size_t)(csz & 1u);
        if (pad > len - (chunk_off + (size_t)csz) ||
            (pad != 0u && data[chunk_off + (size_t)csz] != 0u)) {
            return -1;
        }

        if (memcmp(data + off, "fmt ", 4u) == 0) {
            if (has_fmt || !(csz == 16u || (csz == 18u && read_u16le(data + chunk_off + 16u) == 0u))) {
                return -1;
            }
            const uint8_t *fmt = data + chunk_off;
            uint16_t format_tag = read_u16le(fmt);
            channels = read_u16le(fmt + 2u);
            sample_rate = read_u32le(fmt + 4u);
            uint32_t byte_rate = read_u32le(fmt + 8u);
            block_align = read_u16le(fmt + 12u);
            bits_per_sample = read_u16le(fmt + 14u);
            if (format_tag != 1u || (channels != 1u && channels != 2u) ||
                (sample_rate != 22050u && sample_rate != 44100u) ||
                (bits_per_sample != 8u && bits_per_sample != 16u) ||
                block_align != channels * (bits_per_sample / 8u) ||
                byte_rate != sample_rate * block_align) {
                return -1;
            }
            has_fmt = 1;
        } else if (memcmp(data + off, "data", 4u) == 0) {
            if (!has_fmt || has_data) {
                return -1;
            }
            data_off = chunk_off;
            data_size = (size_t)csz;
            has_data = 1;
        } else if (is_riff_container_id(data + off) &&
                   validate_riff_container(data + off, data + chunk_off, (size_t)csz) != 0) {
            return -1;
        }

        off += 8u + (size_t)csz + pad;
    }

    if (off != len || !has_fmt || !has_data || data_size == 0u ||
        data_size % block_align != 0u) {
        return -1;
    }
    size_t frames = data_size / block_align;
    if (frames > SMAC_WAV_MAX_FRAMES || frames > SIZE_MAX / channels) {
        return -1;
    }
    size_t total_samples = frames * channels;
    if (total_samples > SIZE_MAX / sizeof(*tmp.samples)) {
        return -1;
    }
    tmp.samples = malloc(total_samples * sizeof(*tmp.samples));
    if (tmp.samples == NULL) {
        return -1;
    }

    const uint8_t *pcm = data + data_off;
    if (bits_per_sample == 8u) {
        for (size_t i = 0u; i < total_samples; ++i) {
            uint8_t b = pcm[i];
            tmp.samples[i] = (int16_t)(((int)b - 128) * 256);
        }
    } else {
        for (size_t i = 0u; i < total_samples; ++i) {
            tmp.samples[i] = read_i16le(pcm + i * 2u);
        }
    }

    tmp.channels = channels;
    tmp.sample_rate = sample_rate;
    tmp.bits_per_sample = bits_per_sample;
    tmp.frame_count = frames;
    smac_wav_free(out);
    *out = tmp;
    return 0;
}
