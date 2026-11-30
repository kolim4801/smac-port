/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_WVE_H
#define SMAC_FMT_WVE_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_WVE_OK = 0,
    SMAC_WVE_EOF = 1,
    SMAC_WVE_ERR_INVALID = -1,
    SMAC_WVE_ERR_UNAVAILABLE = -2,
    SMAC_WVE_ERR_NOMEM = -3,
    SMAC_WVE_MAX_FILE_BYTES = 64u * 1024u * 1024u,
    SMAC_WVE_MAX_DIM = 1024u,
    SMAC_WVE_MAX_PIXELS = 1024u * 1024u,
    SMAC_WVE_MAX_VIDEO_FRAMES = 16384u,
    SMAC_WVE_MAX_CHUNKS = 65536u,
    SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES = 65536u,
    SMAC_WVE_MAX_AUDIO_CHUNK_BYTES = 128u * 1024u,
    SMAC_WVE_MAX_VIDEO_CHUNK_BYTES = 1024u * 1024u,
    SMAC_WVE_MAX_META_CHUNK_BYTES = 64u * 1024u,
    SMAC_WVE_MAX_STREAMS = 8u
};

typedef void (*smac_wve_audio_sink)(void *user, const int16_t *samples,
                                    size_t frame_count, uint32_t sample_rate,
                                    uint16_t channels);

struct smac_wve_priv;

/**
 * An open smac_wve (priv != NULL) uniquely owns its decoder state and rgba
 * buffer. Callers must not shallow-copy an open smac_wve or pass a shallow
 * copy to smac_wve_next_frame() or smac_wve_close().
 */
typedef struct smac_wve {
    uint16_t width;
    uint16_t height;
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t frame_delay_ms;
    uint32_t audio_sample_rate;
    uint16_t audio_channels;
    uint32_t expected_video_frames;
    uint32_t decoded_video_frames;
    uint64_t decoded_audio_frames;
    int has_frame;
    const uint8_t *rgba;
    struct smac_wve_priv *priv;
} smac_wve;

/**
 * Return 1 if libavutil, libavcodec, libavformat, the "ea" demuxer, and
 * the "eatqi" and "adpcm_ea" decoders load and the ABI major/minor checks
 * pass. Return 0 otherwise.
 */
int smac_wve_available(void);

/**
 * Open a WVE stream from memory and return SMAC_WVE_OK on success.
 *
 * data and out must be non-NULL, out->priv must be NULL, and len must be in
 * [16, SMAC_WVE_MAX_FILE_BYTES], inclusive. Invalid arguments, including an
 * already-open object (out->priv != NULL), return SMAC_WVE_ERR_INVALID.
 * Every error leaves *out byte-for-byte unchanged, including padding.
 *
 * Pure C11 validates the flat little-endian EA chunk stream in
 * [data, data + len) before copying it or loading libav*. Chunk headers
 * are [4-byte tag][uint32le size]. Each size includes its header, is at
 * least 8, and must fit in the buffer. At most SMAC_WVE_MAX_CHUNKS chunks
 * are allowed. Parsing must end exactly at data + len.
 *
 * Only "SCHl", "SCCl", "pIQT", "SCDl", and "SCEl" tags are allowed.
 * Require exactly one "SCHl" at chunk 0, with size >= 13,
 * size <= SMAC_WVE_MAX_META_CHUNK_BYTES, and a leading "PT\0\0" tag
 * (bytes 8..11). Bounded TLV entries must end in 0xFF, with any trailing
 * padding bytes set to zero. The 0xFD audio group is optional unless
 * SCCl > 0. If present, it must contain exactly one 0x82 channel tag
 * (1 byte equal to 2, stereo), exactly one 0x83 codec tag (1 byte equal
 * to 7, EA ADPCM), and at most one 0x84 big-endian sample-rate tag
 * (1 to 4 bytes encoding a value in [1, 192000]).
 *
 * "SCEl" must appear exactly once as
 * the final chunk, with zero bytes after it. "SCCl" must appear exactly
 * once, have size >= 12, and contain a 4-byte little-endian count equal
 * to the exact number of "SCDl" chunks. "SCCl" and "SCEl" must have size
 * at most SMAC_WVE_MAX_META_CHUNK_BYTES. Before loading libav*,
 * pure-C11 validation checks every "SCDl" chunk:
 * size > 20, size <= SMAC_WVE_MAX_AUDIO_CHUNK_BYTES, (size - 20) % 30 == 0, and count2 = ((size - 20) / 30) * 28 <= SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES.
 * With count1 read from bytes 8..11 as little-endian, 0 < count1 <= count2 and count2 - count1 < 28. Only the final "SCDl" chunk may have count1 < count2.
 * There must be 1 through SMAC_WVE_MAX_VIDEO_FRAMES "pIQT" chunks,
 * inclusive. Each must have size >= 12 and at most
 * SMAC_WVE_MAX_VIDEO_CHUNK_BYTES and store dimensions as
 * [uint16le width][uint16le height]. Dimensions must agree across all
 * "pIQT" chunks, be even and in [2, SMAC_WVE_MAX_DIM], and satisfy
 * width * height <= SMAC_WVE_MAX_PIXELS. Any container violation returns
 * SMAC_WVE_ERR_INVALID.
 *
 * After validation, smac_wve_open copies [data, data + len) into an owned
 * immutable snapshot buffer. The caller may free or reuse data immediately
 * after smac_wve_open returns. Allocation failure returns SMAC_WVE_ERR_NOMEM.
 * Return SMAC_WVE_ERR_UNAVAILABLE for a valid container if runtime library
 * compatibility checks fail or SMAC_HAVE_LIBAV_FORMAT_HEADERS is absent.
 *
 * Attach a bounded read-only custom AVIOContext backed by the immutable
 * buffer (AVFMT_FLAG_CUSTOM_IO, all reads and seeks bounded strictly to
 * [0, len]) to the "ea" demuxer (max_streams = SMAC_WVE_MAX_STREAMS,
 * probesize = 262144, max_analyze_duration = 500000, max_index_size = 1048576)
 * without calling avformat_find_stream_info.
 * Streams are matched strictly by codecpar->codec_type. Exactly one video
 * stream must use AV_CODEC_ID_TQI ("eatqi") and have a positive time_base
 * (fps_num = time_base.den, fps_den = time_base.num). Zero or one audio
 * stream is allowed. If present, it must use AV_CODEC_ID_ADPCM_EA
 * ("adpcm_ea") with exactly 2 channels (stereo) and 1 through 192000 Hz.
 * If the container declares one or more SCDl chunks (SCCl > 0), the
 * demuxer must expose an AV_CODEC_ID_ADPCM_EA audio stream. Otherwise,
 * smac_wve_open fails with SMAC_WVE_ERR_INVALID.
 * Decoders use thread_count = 1, AV_EF_CRCCHECK | AV_EF_EXPLODE,
 * max_pixels = SMAC_WVE_MAX_PIXELS, and
 * max_samples = SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES * 2.
 *
 * On open, out->rgba is zero-initialized and out->has_frame == 0
 * before the first smac_wve_next_frame call.
 */
int smac_wve_open(const uint8_t *data, size_t len, smac_wve *out);

/**
 * Advance until one video frame is decoded and return SMAC_WVE_OK.
 * Deliver interleaved audio along the way to audio_cb(user, ...) when
 * audio_cb is non-NULL and frame_count > 0.
 * audio_cb must not call smac_wve_open, smac_wve_next_frame, or
 * smac_wve_close on the active wve. A re-entrant smac_wve_next_frame call
 * returns SMAC_WVE_ERR_INVALID immediately. If audio_cb calls
 * smac_wve_close on wve, teardown is deferred until audio_cb returns.
 * Then *wve is zeroed and smac_wve_next_frame returns SMAC_WVE_ERR_INVALID.
 *
 * Any demuxed packet flagged AV_PKT_FLAG_CORRUPT fails closed with
 * SMAC_WVE_ERR_INVALID before reaching the decoders. Audio PCM for a
 * packet is delivered to audio_cb and counted in decoded_audio_frames
 * only after confirming the packet produced strictly one valid frame
 * with no second frame or trailing receive error.
 *
 * Return SMAC_WVE_ERR_INVALID for any decoded audio frame with
 * nb_samples <= 0 or nb_samples > SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES,
 * for extra or missing audio packets, or for mid-stream
 * EA ADPCM sample-count mismatches.
 *
 * Every SCDl audio packet must satisfy size > 12,
 * size <= SMAC_WVE_MAX_AUDIO_CHUNK_BYTES,
 * (size - 12) % 30 == 0, and
 * count2 = ((size - 12) / 30) * 28 samples
 * <= SMAC_WVE_MAX_AUDIO_CHUNK_SAMPLES with count1 > 0 (where count1 is
 * the 4-byte LE sample count in bytes 0..3):
 * - Ordinary packets must satisfy count1 == count2, and libavcodec must
 *   decode a single frame of exactly count2 samples.
 * - Only the final stereo packet (audio_pkts_seen == SCCl count) may
 *   satisfy 0 < count1 < count2 with
 *   count2 - count1 < 28, in which case a temporary packet copy whose
 *   first 4 bytes are set to count2 must decode a single frame of exactly
 *   count2 samples and deliver only the first count1 stereo frames.
 * - Any mismatch, multiple frames per packet, non-positive or unexpected
 *   sample count, extra/missing audio packets, or truncated decode fails
 *   closed immediately with SMAC_WVE_ERR_INVALID before delivering partial audio.
 *
 * Reject mid-stream dimension or format changes, video other than YUV420P,
 * audio other than S16 or S16P, and any frame with decode_error_flags != 0
 * or (flags & AV_FRAME_FLAG_CORRUPT) != 0 with SMAC_WVE_ERR_INVALID.
 *
 * Convert YUV420P using full-range BT.601 to tightly packed RGBA32
 * (R, G, B, 255) in wve->rgba. Set has_frame = 1, increment
 * decoded_video_frames, and compute frame_delay_ms from the video
 * time_base using integer carry.
 *
 * At demux EOF, flush remaining video frames and flush the audio decoder
 * to confirm EOF without emitting PCM. Any PCM frame produced during
 * audio flush fails closed with SMAC_WVE_ERR_INVALID. Require that
 * decoded_video_frames == expected_video_frames and that all declared
 * SCDl audio packets were processed (audio_pkts_seen == the container
 * SCCl count). A mismatch returns SMAC_WVE_ERR_INVALID.
 *
 * Subsequent calls after SMAC_WVE_EOF continue to return SMAC_WVE_EOF.
 * Fatal decode or container errors latch SMAC_WVE_ERR_INVALID. Stepping
 * allocation failures (AVERROR(ENOMEM) or packet-copy allocation failure)
 * latch SMAC_WVE_ERR_NOMEM. Subsequent calls return the latched error.
 * A NULL or closed wve returns SMAC_WVE_ERR_INVALID.
 */
int smac_wve_next_frame(smac_wve *wve, smac_wve_audio_sink audio_cb, void *user);

/**
 * Release all stream and decoder resources and zero *wve.
 * Close an open stream only through its unique owning smac_wve instance,
 * never through a shallow copy.
 * Safe to call with NULL or an already-closed object.
 */
void smac_wve_close(smac_wve *wve);

#endif
