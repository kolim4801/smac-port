/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hd_img.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t u16le(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t u16be(const uint8_t *p)
{
  return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t u32le(const uint8_t *p)
{
  return u16le(p) | (u16le(p + 2) << 16);
}

static uint32_t u32be(const uint8_t *p)
{
  return (u16be(p) << 16) | u16be(p + 2);
}

static uint32_t crc32(const uint8_t *data, size_t len)
{
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
  }
  return crc ^ 0xFFFFFFFFu;
}

static uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
  return ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | a;
}

static uint32_t bgr_pixel(const uint8_t *p, size_t channels)
{
  return rgba(p[2], p[1], p[0], channels == 4 ? p[3] : 255);
}

static bool valid_dimensions(uint32_t width, uint32_t height)
{
  return width && height && width <= SMAC_HD_IMG_MAX_DIM &&
         height <= SMAC_HD_IMG_MAX_DIM &&
         (uint64_t)width * height <= SIZE_MAX / sizeof(uint32_t);
}

static int decode_bmp(const uint8_t *data, size_t len, smac_hd_image *out)
{
  if (len < 18)
    return -1;

  uint32_t file_size = u32le(data + 2);
  uint32_t offset = u32le(data + 10);
  uint32_t header_size = u32le(data + 14);
  if (file_size > len || offset > file_size || offset < 14 ||
      header_size > offset - 14)
    return -1;

  uint32_t width, height, planes, depth;
  bool top_down = false;
  if (header_size == 12) {
    width = u16le(data + 18);
    height = u16le(data + 20);
    planes = u16le(data + 22);
    depth = u16le(data + 24);
    if (depth != 24)
      return -1;
  } else {
    if (header_size < 40 || u32le(data + 30) != 0)
      return -1;
    width = u32le(data + 18);
    height = u32le(data + 22);
    top_down = (height & UINT32_C(0x80000000)) != 0;
    if (top_down)
      height = UINT32_MAX - height + 1u;
    planes = u16le(data + 26);
    depth = u16le(data + 28);
  }
  if (planes != 1 || (depth != 24 && depth != 32) ||
      !valid_dimensions(width, height))
    return -1;

  size_t channels = depth / 8;
  /* The dimension limit bounds the padded stride to 16384 bytes. */
  size_t stride = ((size_t)width * channels + 3u) & ~(size_t)3u;
  if (height > (file_size - offset) / stride)
    return -1;

  uint32_t *pixels = malloc((size_t)width * height * sizeof(*pixels));
  if (!pixels)
    return -1;
  for (size_t y = 0; y < height; ++y) {
    size_t source_y = top_down ? y : height - 1u - y;
    const uint8_t *row = data + offset + source_y * stride;
    for (size_t x = 0; x < width; ++x)
      pixels[y * width + x] = bgr_pixel(row + x * channels, 3u);
  }
  *out = (smac_hd_image){pixels, width, height};
  return 0;
}

static int decode_tga(const uint8_t *data, size_t len, smac_hd_image *out)
{
  if (len < 18 || data[1] != 0 || (data[2] != 2 && data[2] != 10) ||
      (data[16] != 24 && data[16] != 32) || (data[17] & 0xC0u) != 0)
    return -1;

  uint32_t width = u16le(data + 12);
  uint32_t height = u16le(data + 14);
  size_t pos = 18u + data[0];
  if (pos > len || !valid_dimensions(width, height))
    return -1;

  bool rle = data[2] == 10;
  bool top_down = (data[17] & 0x20u) != 0;
  bool right_to_left = (data[17] & 0x10u) != 0;
  size_t channels = data[16] / 8;
  size_t count = (size_t)width * height;
  if (!rle && count > (len - pos) / channels)
    return -1;

  uint32_t *pixels = malloc(count * sizeof(*pixels));
  if (!pixels)
    return -1;
  size_t written = 0;
  while (written < count) {
    size_t run = count - written;
    bool repeat = false;
    if (rle) {
      if (pos == len)
        goto fail;
      uint8_t packet = data[pos++];
      run = (packet & 0x7Fu) + 1u;
      repeat = (packet & 0x80u) != 0;
    }
    size_t source_pixels = repeat ? 1u : run;
    if (run > count - written || source_pixels > (len - pos) / channels)
      goto fail;
    for (size_t i = 0; i < run; ++i, ++written) {
      size_t y = written / width;
      size_t x = written % width;
      if (!top_down)
        y = height - 1u - y;
      if (right_to_left)
        x = width - 1u - x;
      pixels[y * width + x] = bgr_pixel(data + pos + (repeat ? 0 : i * channels),
                                       channels);
    }
    pos += source_pixels * channels;
  }
  *out = (smac_hd_image){pixels, width, height};
  return 0;

fail:
  free(pixels);
  return -1;
}

enum { DEFLATE_MAX_BITS = 15, DEFLATE_MAX_SYMBOLS = 288 };

typedef struct {
  const uint8_t *next;
  const uint8_t *end;
  uint32_t bits;
  unsigned available;
} bit_reader;

typedef struct {
  unsigned count[DEFLATE_MAX_BITS + 1];
  unsigned symbols[DEFLATE_MAX_SYMBOLS];
  unsigned max_bits;
} huffman;

/* Requests are at most 16 bits. A successful read leaves at most 7 queued. */
static int read_bits(bit_reader *reader, unsigned n, unsigned *out)
{
  while (reader->available < n) {
    if (reader->next == reader->end)
      return -1;
    reader->bits |= (uint32_t)*reader->next++ << reader->available;
    reader->available += 8;
  }
  *out = (unsigned)(reader->bits & ((UINT32_C(1) << n) - 1u));
  reader->bits >>= n;
  reader->available -= n;
  return 0;
}

static int build_huffman(huffman *tree, const uint8_t *lengths, unsigned size,
                         bool allow_single)
{
  memset(tree->count, 0, sizeof(tree->count));
  tree->max_bits = 0;
  for (unsigned i = 0; i < size; ++i) {
    unsigned n = lengths[i];
    if (n > DEFLATE_MAX_BITS)
      return -1;
    if (n != 0)
      ++tree->count[n];
    if (n > tree->max_bits)
      tree->max_bits = n;
  }
  if (tree->max_bits == 0)
    return allow_single ? 0 : -1;

  unsigned remaining = 1;
  unsigned offset[DEFLATE_MAX_BITS + 1];
  unsigned next = 0;
  for (unsigned n = 1; n <= tree->max_bits; ++n) {
    remaining *= 2;
    if (tree->count[n] > remaining)
      return -1;
    remaining -= tree->count[n];
    offset[n] = next;
    next += tree->count[n];
  }
  if (remaining != 0 && !(allow_single && tree->max_bits == 1))
    return -1;

  for (unsigned i = 0; i < size; ++i) {
    unsigned n = lengths[i];
    if (n != 0)
      tree->symbols[offset[n]++] = i;
  }
  return 0;
}

static int read_symbol(bit_reader *reader, const huffman *tree, unsigned *out)
{
  unsigned code = 0, first = 0, index = 0;
  for (unsigned n = 1; n <= tree->max_bits; ++n) {
    unsigned bit;
    if (read_bits(reader, 1, &bit) != 0)
      return -1;
    code = (code << 1) | bit;
    unsigned count = tree->count[n];
    if (code >= first && code - first < count) {
      *out = tree->symbols[index + code - first];
      return 0;
    }
    index += count;
    first = (first + count) << 1;
  }
  return -1;
}

static int fixed_huffman(huffman *literal, huffman *distance)
{
  uint8_t lengths[DEFLATE_MAX_SYMBOLS];
  memset(lengths, 8, 144);
  memset(lengths + 144, 9, 112);
  memset(lengths + 256, 7, 24);
  memset(lengths + 280, 8, 8);
  if (build_huffman(literal, lengths, DEFLATE_MAX_SYMBOLS, false) != 0)
    return -1;
  memset(lengths, 5, 32);
  return build_huffman(distance, lengths, 32, false);
}

static int dynamic_huffman(bit_reader *reader, huffman *literal, huffman *distance)
{
  static const uint8_t order[] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
  };
  uint8_t code_lengths[19] = {0};
  uint8_t lengths[286 + 32];
  unsigned hlit, hdist, hclen;
  if (read_bits(reader, 5, &hlit) != 0 || hlit > 29 ||
      read_bits(reader, 5, &hdist) != 0 || read_bits(reader, 4, &hclen) != 0)
    return -1;
  hlit += 257;
  hdist += 1;
  hclen += 4;
  for (unsigned i = 0; i < hclen; ++i) {
    unsigned n;
    if (read_bits(reader, 3, &n) != 0)
      return -1;
    code_lengths[order[i]] = (uint8_t)n;
  }

  huffman codes;
  if (build_huffman(&codes, code_lengths, 19, false) != 0)
    return -1;
  unsigned total = hlit + hdist;
  unsigned i = 0;
  while (i < total) {
    unsigned symbol;
    if (read_symbol(reader, &codes, &symbol) != 0)
      return -1;
    if (symbol < 16) {
      lengths[i++] = (uint8_t)symbol;
      continue;
    }
    unsigned value = 0, extra, base;
    if (symbol == 16) {
      if (i == 0)
        return -1;
      value = lengths[i - 1];
      extra = 2;
      base = 3;
    } else if (symbol == 17) {
      extra = 3;
      base = 3;
    } else {
      extra = 7;
      base = 11;
    }
    unsigned repeat;
    if (read_bits(reader, extra, &repeat) != 0 || repeat + base > total - i)
      return -1;
    repeat += base;
    memset(lengths + i, (int)value, repeat);
    i += repeat;
  }
  if (lengths[256] == 0 || build_huffman(literal, lengths, hlit, true) != 0)
    return -1;
  return build_huffman(distance, lengths + hlit, hdist, true);
}

static int inflate_codes(bit_reader *reader, const huffman *literal,
                         const huffman *distance, size_t window, uint8_t *out,
                         size_t size, size_t *written)
{
  static const uint16_t length_base[] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
  };
  static const uint8_t length_extra[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
  };
  static const uint16_t distance_base[] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
    12289, 16385, 24577
  };
  size_t pos = *written;
  for (;;) {
    unsigned symbol;
    if (read_symbol(reader, literal, &symbol) != 0)
      return -1;
    if (symbol < 256) {
      if (pos == size)
        return -1;
      out[pos++] = (uint8_t)symbol;
      continue;
    }
    if (symbol == 256) {
      *written = pos;
      return 0;
    }
    if (symbol > 285)
      return -1;

    unsigned length_code = symbol - 257;
    unsigned extra;
    if (read_bits(reader, length_extra[length_code], &extra) != 0)
      return -1;
    size_t length = (size_t)length_base[length_code] + extra;
    unsigned distance_code;
    if (read_symbol(reader, distance, &distance_code) != 0 || distance_code >= 30)
      return -1;
    unsigned distance_bits = distance_code < 4 ? 0 : distance_code / 2 - 1;
    if (read_bits(reader, distance_bits, &extra) != 0)
      return -1;
    size_t back = (size_t)distance_base[distance_code] + extra;
    if (back > pos || back > window || length > size - pos)
      return -1;
    /* A match may read bytes produced earlier in the same match. */
    for (size_t i = 0; i < length; ++i, ++pos)
      out[pos] = out[pos - back];
  }
}

static uint32_t adler32(const uint8_t *data, size_t len)
{
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < len; ++i) {
    a += data[i];
    if (a >= 65521u)
      a -= 65521u;
    b += a;
    if (b >= 65521u)
      b -= 65521u;
  }
  return (b << 16) | a;
}

static int inflate_zlib(const uint8_t *data, size_t len, uint8_t *out, size_t size)
{
  if (len < 6 || (data[0] & 15u) != 8 || (data[0] >> 4) > 7 ||
      (data[1] & 0x20u) != 0 || u16be(data) % 31u != 0)
    return -1;
  size_t window = (size_t)1 << ((data[0] >> 4) + 8u);
  bit_reader reader = {data + 2, data + len - 4, 0, 0};
  size_t written = 0;
  unsigned header;
  do {
    if (read_bits(&reader, 3, &header) != 0)
      return -1;
    unsigned type = header >> 1;
    if (type == 0) {
      reader.bits = 0;
      reader.available = 0;
      if (reader.end - reader.next < 4)
        return -1;
      uint32_t count = u16le(reader.next);
      uint32_t complement = u16le(reader.next + 2);
      reader.next += 4;
      if ((count ^ complement) != 0xFFFFu || count > size - written ||
          count > (size_t)(reader.end - reader.next))
        return -1;
      memcpy(out + written, reader.next, count);
      reader.next += count;
      written += count;
    } else {
      huffman literal, distance;
      if (type == 3)
        return -1;
      int result = type == 1 ? fixed_huffman(&literal, &distance)
                             : dynamic_huffman(&reader, &literal, &distance);
      if (result != 0 ||
          inflate_codes(&reader, &literal, &distance, window, out, size, &written) != 0)
        return -1;
    }
  } while ((header & 1u) == 0);

  if (written != size || reader.next != reader.end ||
      adler32(out, size) != u32be(reader.end))
    return -1;
  return 0;
}

static int decode_png(const uint8_t *data, size_t len, smac_hd_image *out)
{
  static const uint8_t signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  uint8_t *idat = NULL, *raw = NULL;
  uint32_t *pixels = NULL;
  size_t idat_len = 0, pos = 8, channels = 0;
  uint32_t width = 0, height = 0;
  uint16_t trns_r = 0, trns_g = 0, trns_b = 0;
  bool ihdr = false, have_idat = false, end_idat = false, iend = false;
  bool have_trns = false;
  int result = -1;

  if (len < sizeof(signature) || memcmp(data, signature, sizeof(signature)) != 0)
    return -1;
  while (pos < len) {
    if (len - pos < 12)
      goto done;
    size_t chunk_len = u32be(data + pos);
    const uint8_t *type = data + pos + 4;
    if (chunk_len > len - pos - 12)
      goto done;
    const uint8_t *chunk = data + pos + 8;
    if (crc32(type, chunk_len + 4) != u32be(data + pos + 8 + chunk_len))
      goto done;
    if (!ihdr && memcmp(type, "IHDR", 4) != 0)
      goto done;
    if (memcmp(type, "IHDR", 4) == 0) {
      if (ihdr || chunk_len != 13)
        goto done;
      width = u32be(chunk);
      height = u32be(chunk + 4);
      if (!valid_dimensions(width, height) || chunk[8] != 8 ||
          (chunk[9] != 2 && chunk[9] != 6) || chunk[10] != 0 ||
          chunk[11] != 0 || chunk[12] != 0)
        goto done;
      channels = chunk[9] == 2 ? 3u : 4u;
      ihdr = true;
    } else if (memcmp(type, "tRNS", 4) == 0) {
      if (!ihdr || have_idat || have_trns || channels == 4 || chunk_len != 6)
        goto done;
      trns_r = (uint16_t)u16be(chunk);
      trns_g = (uint16_t)u16be(chunk + 2);
      trns_b = (uint16_t)u16be(chunk + 4);
      have_trns = true;
    } else if (memcmp(type, "IDAT", 4) == 0) {
      if (end_idat || chunk_len > SMAC_HD_IMG_MAX_BYTES - idat_len)
        goto done;
      if (chunk_len) {
        uint8_t *next = realloc(idat, idat_len + chunk_len);
        if (!next)
          goto done;
        idat = next;
        memcpy(idat + idat_len, chunk, chunk_len);
        idat_len += chunk_len;
      }
      have_idat = true;
    } else if (memcmp(type, "IEND", 4) == 0) {
      if (!have_idat || chunk_len != 0)
        goto done;
      iend = true;
      pos += chunk_len + 12;
      break;
    } else {
      if (have_idat)
        end_idat = true;
      /* PLTE is optional for truecolor images; other critical chunks are unknown. */
      if ((type[0] & 0x20u) == 0 && memcmp(type, "PLTE", 4) != 0)
        goto done;
      if (memcmp(type, "PLTE", 4) == 0 && have_idat)
        goto done;
    }
    pos += chunk_len + 12;
  }
  if (!iend || pos != len || !idat_len)
    goto done;

  size_t stride = (size_t)width * channels;
  size_t raw_size = (stride + 1u) * height;
  if (raw_size > SMAC_HD_IMG_MAX_BYTES)
    goto done;
  raw = malloc(raw_size);
  pixels = malloc((size_t)width * height * sizeof(*pixels));
  if (!raw || !pixels || inflate_zlib(idat, idat_len, raw, raw_size) != 0)
    goto done;

  for (size_t y = 0; y < height; ++y) {
    uint8_t *row = raw + y * (stride + 1u) + 1u;
    const uint8_t *prev = y ? row - (stride + 1u) : NULL;
    unsigned filter = row[-1];
    if (filter > 4)
      goto done;
    for (size_t x = 0; x < stride; ++x) {
      unsigned a = x >= channels ? row[x - channels] : 0;
      unsigned b = prev ? prev[x] : 0;
      unsigned c = prev && x >= channels ? prev[x - channels] : 0;
      unsigned predictor = 0;
      if (filter == 1)
        predictor = a;
      else if (filter == 2)
        predictor = b;
      else if (filter == 3)
        predictor = (a + b) / 2u;
      else if (filter == 4) {
        int p = (int)a + (int)b - (int)c;
        int pa = abs(p - (int)a), pb = abs(p - (int)b), pc = abs(p - (int)c);
        predictor = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
      }
      row[x] = (uint8_t)(row[x] + predictor);
    }
    for (size_t x = 0; x < width; ++x) {
      const uint8_t *p = row + x * channels;
      uint8_t alpha = channels == 4 ? p[3] :
          (have_trns && (uint16_t)p[0] == trns_r && (uint16_t)p[1] == trns_g &&
           (uint16_t)p[2] == trns_b ? 0x00u : 0xFFu);
      pixels[y * width + x] = rgba(p[0], p[1], p[2], alpha);
    }
  }
  *out = (smac_hd_image){pixels, width, height};
  pixels = NULL;
  result = 0;
done:
  free(pixels);
  free(raw);
  free(idat);
  return result;
}

int smac_hd_img_decode(const uint8_t *data, size_t len, smac_hd_image *out)
{
  if (!out)
    return -1;
  *out = (smac_hd_image){0};
  if (!data || len > SMAC_HD_IMG_MAX_BYTES)
    return -1;
  if (len >= 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0)
    return decode_png(data, len, out);
  if (len >= 2 && data[0] == 'B' && data[1] == 'M')
    return decode_bmp(data, len, out);
  return decode_tga(data, len, out);
}

int smac_hd_img_load_file(const char *path, smac_hd_image *out)
{
  if (!out)
    return -1;
  *out = (smac_hd_image){0};
  if (!path)
    return -1;
  FILE *file = fopen(path, "rb");
  if (!file)
    return -1;
  uint8_t *data = NULL;
  int result = -1;
  if (fseek(file, 0, SEEK_END) != 0)
    goto done;
  long length = ftell(file);
  if (length <= 0 || (unsigned long)length > SMAC_HD_IMG_MAX_BYTES ||
      fseek(file, 0, SEEK_SET) != 0)
    goto done;
  data = malloc((size_t)length);
  if (!data || fread(data, 1, (size_t)length, file) != (size_t)length)
    goto done;
  result = smac_hd_img_decode(data, (size_t)length, out);
done:
  free(data);
  fclose(file);
  return result;
}

void smac_hd_img_free(smac_hd_image *img)
{
  if (img) {
    free(img->rgba);
    *img = (smac_hd_image){0};
  }
}
