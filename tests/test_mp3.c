/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L

#include "fmt/fmt.h"
#include "fmt/mp3.h"
#include "vfs/vfs.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
#include <sys/stat.h>

#define CHECK(cond) do {                                                     \
    if (!(cond)) {                                                           \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        goto cleanup;                                                        \
    }                                                                        \
} while (0)

enum { FRAME_BYTES = 208, TWO_FRAMES = 2 * FRAME_BYTES, OWNER_FILES = 154 };

static const uint8_t silent_frame[FRAME_BYTES] = {0xff, 0xf3, 0x80, 0xc4};
static const char mm_marker[] = "18273645";
static const char mm_signature[] = "Brava Software Inc.             ";
static const char mm_version[] = "2.50            ";

static size_t put_musicmatch(uint8_t *dst, size_t pad, size_t audio_bytes)
{
    static const char header[] = "18273645\0\0" "1.010000\0\0" "2.500000\0\0";
    uint8_t *tag = dst + pad;
    uint32_t base = (uint32_t)audio_bytes;
    const uint32_t offsets[] = {base, base + 4u, base + 8u, base + 12u,
                                base + 268u};

    memset(dst, 0, pad);
    memcpy(tag, header, sizeof header - 1u);
    memset(tag + 30u, ' ', 226u);
    tag[256] = 8u;
    tag[257] = 0u;
    memcpy(tag + 258u, "clip.mp3", 8u);
    memset(tag + 266u, 0, 4u);
    memset(tag + 270u, '-', 24u);
    for (size_t i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
        uint8_t *offset = tag + 294u + 4u * i;
        for (unsigned byte = 0; byte < 4u; ++byte)
            offset[byte] = (uint8_t)(offsets[i] >> (8u * byte));
    }
    memcpy(tag + 314u, mm_signature, sizeof mm_signature - 1u);
    memcpy(tag + 346u, mm_version, sizeof mm_version - 1u);
    return pad + 362u;
}

static int decode_preserves_sentinel(const uint8_t *data, size_t len,
                                     int expected)
{
    smac_mp3 before = {22050u, 1u, 16u, 123u, NULL};
    smac_mp3 after;
    memcpy(&after, &before, sizeof before);

    int status = smac_mp3_decode(data, len, &after);
    int unchanged = memcmp(&before, &after, sizeof before) == 0;
    if (status == SMAC_MP3_OK)
        smac_mp3_free(&after);
    return status == expected && unchanged;
}

static int check_tagged_decode(const uint8_t *data, size_t len, int available)
{
    if (!available)
        return decode_preserves_sentinel(data, len, SMAC_MP3_ERR_UNAVAILABLE);

    smac_mp3 audio = {0};
    int status = smac_mp3_decode(data, len, &audio);
    int pass = status == SMAC_MP3_OK && audio.frame_count == 1152u;
    smac_mp3_free(&audio);
    return pass;
}

static int check_availability(int available, int is_owner)
{
    const char *req = getenv("SMAC_REQUIRE_LIBAV");
    const char *disable_libav = getenv("SMAC_DISABLE_LIBAV");
    int require_libav = req != NULL && strcmp(req, "1") == 0;
    int disabled = disable_libav != NULL && strcmp(disable_libav, "1") == 0;
    if (require_libav && disabled)
        return 0;
    if (require_libav)
        return available == 1;
    if (disabled)
        return available == 0;
    if (is_owner) {
        const char *allow = getenv("SMAC_ALLOW_UNAVAILABLE_OWNER");
        if (allow == NULL || strcmp(allow, "1") != 0)
            return available == 1;
    }
#ifndef SMAC_BUILD_LIBAV
    return available == 0;
#else
    return available == 0 || available == 1;
#endif
}

static int test_mp3_synthetic(void)
{
    const uint8_t id3v23[20] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, 10};
    const uint8_t id3v24[18] = {'I', 'D', '3', 4, 0, 0, 0, 0, 0, 8};
    uint8_t frames[3 * FRAME_BYTES];
    uint8_t tagged[TWO_FRAMES + 512u];
    uint8_t bad[TWO_FRAMES];
    smac_mp3 audio = {0};
    int result = 1;
    int available = smac_mp3_available();
    CHECK(check_availability(available, 0));
    size_t trailer_len;
    const size_t mm_pad = 12u;
    uint8_t *mm_tag = tagged + TWO_FRAMES + mm_pad;

    for (size_t i = 0; i < sizeof frames; i += FRAME_BYTES)
        memcpy(frames + i, silent_frame, sizeof silent_frame);

    CHECK(decode_preserves_sentinel(NULL, sizeof frames, SMAC_MP3_ERR_INVALID));
    for (size_t len = 0; len < 4u; ++len)
        CHECK(decode_preserves_sentinel(frames, len, SMAC_MP3_ERR_INVALID));

    if (available) {
        smac_mp3 before;
        CHECK(smac_mp3_decode(frames, sizeof frames, &audio) == SMAC_MP3_OK);
        CHECK(audio.sample_rate == 22050u && audio.channels == 1u);
        CHECK(audio.bits_per_sample == 16u && audio.frame_count == 1728u);
        CHECK(audio.samples != NULL);
        for (size_t i = 0; i < audio.frame_count; ++i)
            CHECK(abs(audio.samples[i]) <= 64);

        /* Leak checking can detect a lost first allocation on overwrite. */
        CHECK(smac_mp3_decode(frames, TWO_FRAMES, &audio) == SMAC_MP3_OK);
        CHECK(audio.frame_count == 1152u && audio.samples != NULL);
        memcpy(&before, &audio, sizeof before);
        CHECK(smac_mp3_decode(frames, FRAME_BYTES - 1u, &audio) ==
              SMAC_MP3_ERR_INVALID);
        CHECK(memcmp(&before, &audio, sizeof before) == 0);
        smac_mp3_free(&audio);
    } else {
        CHECK(decode_preserves_sentinel(frames, sizeof frames,
                                        SMAC_MP3_ERR_UNAVAILABLE));
    }

    memcpy(tagged, id3v23, sizeof id3v23);
    memcpy(tagged + sizeof id3v23, frames, TWO_FRAMES);
    CHECK(check_tagged_decode(tagged, sizeof id3v23 + TWO_FRAMES, available));

    memcpy(tagged, id3v24, sizeof id3v24);
    memcpy(tagged + sizeof id3v24, frames, TWO_FRAMES);
    CHECK(check_tagged_decode(tagged, sizeof id3v24 + TWO_FRAMES, available));

    memcpy(tagged, frames, TWO_FRAMES);
    memset(tagged + TWO_FRAMES, 0, 128u);
    memcpy(tagged + TWO_FRAMES, "TAG", 3u);
    CHECK(check_tagged_decode(tagged, TWO_FRAMES + 128u, available));

    trailer_len = put_musicmatch(tagged + TWO_FRAMES, mm_pad, TWO_FRAMES);
    CHECK(check_tagged_decode(tagged, TWO_FRAMES + trailer_len, available));
    mm_tag[349] = '1';
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    mm_tag[349] = '0';
    mm_tag[271] = '?';
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    mm_tag[271] = '-';
    mm_tag[310] ^= 1u;
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    mm_tag[310] ^= 1u;
    memset(mm_tag + 294u, 0, 4u);
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    put_musicmatch(tagged + TWO_FRAMES, mm_pad, TWO_FRAMES);
    put_musicmatch(tagged + TWO_FRAMES, mm_pad, TWO_FRAMES + 28u);
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    put_musicmatch(tagged + TWO_FRAMES, mm_pad, TWO_FRAMES);
    memset(mm_tag, 'x', sizeof mm_marker - 1u);
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));
    trailer_len = put_musicmatch(tagged + TWO_FRAMES, SMAC_MP3_MAX_MM_PAD + 1u,
                                 TWO_FRAMES);
    CHECK(decode_preserves_sentinel(tagged, TWO_FRAMES + trailer_len,
                                    SMAC_MP3_ERR_INVALID));

    put_musicmatch(tagged + TWO_FRAMES, mm_pad, TWO_FRAMES);
    memmove(mm_tag + 319u, mm_tag + 294u, 20u);
    mm_tag[256] = 45u;
    mm_tag[257] = 0u;
    memset(mm_tag + 258u, 'A', 45u);
    memset(mm_tag + 303u, '-', 16u);
    memcpy(mm_tag + 339u, mm_signature, sizeof mm_signature - 1u);
    memcpy(mm_tag + 371u, mm_version, sizeof mm_version - 1u);
    trailer_len = mm_pad + 387u;
    CHECK(check_tagged_decode(tagged, TWO_FRAMES + trailer_len, available));

    CHECK(decode_preserves_sentinel(frames, FRAME_BYTES + 100u,
                                    SMAC_MP3_ERR_INVALID));
    CHECK(decode_preserves_sentinel(frames, FRAME_BYTES - 1u,
                                    SMAC_MP3_ERR_INVALID));
    memset(bad, 0, FRAME_BYTES);
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));
    memcpy(bad, frames, FRAME_BYTES);
    bad[1] = 0xf5;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));
    bad[1] = silent_frame[1];
    bad[2] = 0x00;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));
    bad[2] = 0xf0;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));
    bad[2] = 0x8c;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));
    bad[2] = silent_frame[2];
    bad[3] = 0xc2;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES, SMAC_MP3_ERR_INVALID));

    memcpy(bad, frames, FRAME_BYTES);
    memset(bad + FRAME_BYTES, 'x', 16u);
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES + 16u,
                                    SMAC_MP3_ERR_INVALID));

    memcpy(bad, frames, sizeof bad);
    bad[FRAME_BYTES + 3u] = 0x04;
    CHECK(decode_preserves_sentinel(bad, sizeof bad, SMAC_MP3_ERR_INVALID));
    bad[FRAME_BYTES + 3u] = silent_frame[3];
    bad[FRAME_BYTES + 2u] = 0x84;
    CHECK(decode_preserves_sentinel(bad, FRAME_BYTES + 192u,
                                    SMAC_MP3_ERR_INVALID));

    memcpy(tagged, id3v23, sizeof id3v23);
    memcpy(tagged + sizeof id3v23, frames, TWO_FRAMES);
    tagged[6] = 0x01;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[6] = 0x80;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[6] = 0;
    tagged[3] = 5;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    CHECK(decode_preserves_sentinel(id3v23, sizeof id3v23, SMAC_MP3_ERR_INVALID));

    memcpy(tagged, id3v23, sizeof id3v23);
    memcpy(tagged + sizeof id3v23, frames, TWO_FRAMES);
    tagged[5] = 0x40;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[5] = 0x80;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[5] = 0x01;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[5] = 0;
    tagged[4] = 0xFF;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));

    tagged[3] = 2;
    tagged[4] = 0;
    tagged[5] = 0x40;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v23 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));

    memcpy(tagged, id3v24, sizeof id3v24);
    memcpy(tagged + sizeof id3v24, frames, TWO_FRAMES);
    tagged[5] = 0x10;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v24 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));
    tagged[5] = 0x40;
    CHECK(decode_preserves_sentinel(tagged, sizeof id3v24 + TWO_FRAMES,
                                    SMAC_MP3_ERR_INVALID));

    result = 0;

cleanup:
    smac_mp3_free(&audio);
    return result;
}

static int oracle_trailer(const uint8_t *tail, size_t len)
{
    if (len == 0u || (len == 128u && memcmp(tail, "TAG", 3u) == 0))
        return 1;
    if (len < 68u ||
        memcmp(tail + len - 48u, mm_signature, sizeof mm_signature - 1u) != 0 ||
        memcmp(tail + len - 16u, mm_version, sizeof mm_version - 1u) != 0)
        return 0;

    const uint8_t *signature = tail + len - 48u;
    size_t pad = 0;
    while (tail < signature && *tail == 0u && pad < 16u) {
        ++tail;
        ++pad;
    }
    return (size_t)(signature - tail) >= sizeof mm_marker - 1u &&
           memcmp(tail, mm_marker, sizeof mm_marker - 1u) == 0;
}

/* Walk the owner corpus using MPEG-2 Layer III header fields and slot sizes. */
static int oracle_mpeg2(const uint8_t *data, size_t len, uint32_t *rate,
                        uint16_t *channels, size_t *mpeg_frames)
{
    static const unsigned bitrates[] = {
        8u, 16u, 24u, 32u, 40u, 48u, 56u, 64u, 80u, 96u, 112u, 128u, 144u, 160u
    };
    static const uint32_t rates[] = {22050u, 24000u, 16000u};
    size_t offset = 0;
    size_t count = 0;
    uint32_t stream_rate = 0;
    uint16_t stream_channels = 0;

    while (len - offset >= 4u) {
        const uint8_t *header = data + offset;
        uint16_t sync = (uint16_t)(((unsigned)header[0] << 8) | header[1]);
        if ((sync & 0xfffeu) != 0xfff2u)
            break;

        unsigned bitrate_code = header[2] / 16u;
        unsigned rate_code = (header[2] / 4u) % 4u;
        if (bitrate_code == 0u || bitrate_code == 15u || rate_code >= 3u)
            return 0;

        uint32_t frame_rate = rates[rate_code];
        uint16_t frame_channels = header[3] >= 0xc0u ? 1u : 2u;
        /* 576 samples per frame, with one-byte slots. */
        size_t frame_bytes = UINT32_C(72000) * bitrates[bitrate_code - 1u] /
                             frame_rate + (header[2] / 2u) % 2u;
        if (frame_bytes > len - offset)
            return 0;
        if (count == 0u) {
            stream_rate = frame_rate;
            stream_channels = frame_channels;
        } else if (frame_rate != stream_rate || frame_channels != stream_channels) {
            return 0;
        }
        ++count;
        offset += frame_bytes;
    }

    if (count == 0u || !oracle_trailer(data + offset, len - offset))
        return 0;
    *rate = stream_rate;
    *channels = stream_channels;
    *mpeg_frames = count;
    return 1;
}

static int compare_paths(const void *lhs, const void *rhs)
{
    const char *left = *(char * const *)lhs;
    const char *right = *(char * const *)rhs;
    return strcasecmp(left, right);
}

static int test_mp3_owner(void)
{
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    char *paths[OWNER_FILES] = {0};
    const char *current_path = NULL;
    char *voices_dir = NULL;
    smac_vfs *vfs = NULL;
    DIR *dir = NULL;
    uint8_t *data = NULL;
    smac_mp3 audio = {0};
    size_t count = 0;
    uint64_t total_frames = 0;
    int result = 1;

    if (owner_dir == NULL || *owner_dir == '\0')
        return 0;

    const char *component = smac_fmt_component();
    CHECK(component != NULL && strcmp(component, "fmt") == 0);
    int available = smac_mp3_available();
    CHECK(check_availability(available, 1));
    vfs = smac_vfs_open(owner_dir, NULL);
    CHECK(vfs != NULL);

    size_t dir_size = strlen(owner_dir) + sizeof "/voices";
    voices_dir = malloc(dir_size);
    CHECK(voices_dir != NULL);
    snprintf(voices_dir, dir_size, "%s/voices", owner_dir);
    dir = opendir(voices_dir);
    CHECK(dir != NULL);

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        size_t len = strlen(entry->d_name);
        if (len < 4u || strcasecmp(entry->d_name + len - 4u, ".mp3") != 0)
            continue;
        CHECK(count < OWNER_FILES);
        size_t path_size = len + sizeof "voices/";
        paths[count] = malloc(path_size);
        CHECK(paths[count] != NULL);
        snprintf(paths[count], path_size, "voices/%s", entry->d_name);
        ++count;
    }
    CHECK(count == OWNER_FILES);
    qsort(paths, count, sizeof paths[0], compare_paths);

    for (size_t i = 0; i < count; ++i) {
        uint32_t oracle_sr;
        uint16_t oracle_ch;
        size_t oracle_mpeg_frames;
        size_t len = 0;

        current_path = paths[i];
        CHECK(smac_vfs_read_file(vfs, current_path, SMAC_MP3_MAX_FILE_BYTES,
                                 &data, &len) == 0);
        CHECK(oracle_mpeg2(data, len, &oracle_sr, &oracle_ch, &oracle_mpeg_frames));
        if (available) {
            int peak = 0;
            CHECK(smac_mp3_decode(data, len, &audio) == SMAC_MP3_OK);
            CHECK(audio.sample_rate == oracle_sr && audio.channels == oracle_ch);
            CHECK(audio.bits_per_sample == 16u && audio.samples != NULL);
            CHECK(audio.frame_count == oracle_mpeg_frames * 576u);
            for (size_t j = 0; j < audio.frame_count * audio.channels; ++j) {
                int magnitude = abs(audio.samples[j]);
                if (magnitude > peak)
                    peak = magnitude;
            }
            CHECK(peak > 0);
            total_frames += audio.frame_count;
            smac_mp3_free(&audio);
        } else {
            CHECK(decode_preserves_sentinel(data, len, SMAC_MP3_ERR_UNAVAILABLE));
        }
        free(data);
        data = NULL;
        current_path = NULL;
    }

    CHECK(!available || total_frames == UINT64_C(86561280));
    result = 0;

cleanup:
    if (result != 0 && current_path != NULL)
        fprintf(stderr, "Owner MP3 entry: %s\n", current_path);
    smac_mp3_free(&audio);
    free(data);
    if (dir != NULL)
        closedir(dir);
    free(voices_dir);
    for (size_t i = 0; i < count; ++i)
        free(paths[i]);
    if (vfs != NULL)
        smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    int result = test_mp3_synthetic();
    result |= test_mp3_owner();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
