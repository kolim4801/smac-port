/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "fmt/fmt.h"
#include "fmt/pcx.h"
#include "vfs/vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do {                                                     \
  if (!(expr)) {                                                             \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
    goto cleanup;                                                            \
  }                                                                          \
} while (0)

enum {
  HEADER_SIZE = 128,
  BODY_SIZE = 8,
  PALETTE_SIZE = 768,
  TRAILER_SIZE = 1 + PALETTE_SIZE,
  PCX_SIZE = HEADER_SIZE + BODY_SIZE + TRAILER_SIZE
};

static void make_pcx(uint8_t data[PCX_SIZE])
{
  static const uint8_t body[BODY_SIZE] = {
    0x01, 0xc1, 0xc5, 0x02, 0x77,
    0xc3, 0x01, 0x00
  };
  static const uint8_t palette[PALETTE_SIZE] = {
    [3 * 0x01] = 11, 22, 33,
    [3 * 0x02] = 44, 55, 66,
    [3 * 0xc5] = 77, 88, 99
  };

  memset(data, 0, PCX_SIZE);
  data[0] = 0x0a;
  data[1] = 5;
  data[2] = 1;
  data[3] = 8;
  data[4] = 10;
  data[6] = 20;
  data[8] = 12;
  data[10] = 21;
  data[65] = 1;
  data[66] = 4;
  data[68] = 1;
  memcpy(data + HEADER_SIZE, body, sizeof body);
  data[HEADER_SIZE + BODY_SIZE] = 0x0c;
  memcpy(data + HEADER_SIZE + BODY_SIZE + 1, palette, sizeof palette);
}

static int test_pcx_synthetic(void)
{
  static const uint8_t pixels[] = {0x01, 0xc5, 0x02, 0x01, 0x01, 0x01};
  static const uint8_t spanning_body[] = {
    0x11, 0x22, 0xc4, 0x55, 0x33, 0x99
  };
  static const uint8_t spanning_pixels[] = {0x11, 0x22, 0x55, 0x55, 0x55, 0x33};
  static const uint8_t opaque[] = {
    11, 22, 33, 255, 77, 88, 99, 255, 44, 55, 66, 255,
    11, 22, 33, 255, 11, 22, 33, 255, 11, 22, 33, 255
  };
  static const uint8_t transparent[] = {
    0, 0, 0, 0, 77, 88, 99, 255, 44, 55, 66, 255,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
  };
  uint8_t data[PCX_SIZE];
  smac_pcx_image img = {0};
  uint8_t *rgba = NULL;
  size_t rlen = 0;
  int result = 1;

  make_pcx(data);
  CHECK(smac_pcx_decode(data, sizeof data, &img) == 0);
  CHECK(img.width == 3 && img.height == 2 && img.pixels != NULL);
  CHECK(memcmp(img.pixels, pixels, sizeof pixels) == 0);
  CHECK(memcmp(img.palette, data + HEADER_SIZE + BODY_SIZE + 1,
               sizeof img.palette) == 0);

  CHECK(smac_pcx_to_rgba32(&img, -1, &rgba, &rlen) == 0);
  CHECK(rgba != NULL && rlen == sizeof opaque);
  CHECK(memcmp(rgba, opaque, sizeof opaque) == 0);
  free(rgba);
  rgba = NULL;
  CHECK(smac_pcx_to_rgba32(&img, 1, &rgba, &rlen) == 0);
  CHECK(rgba != NULL && rlen == sizeof transparent);
  CHECK(memcmp(rgba, transparent, sizeof transparent) == 0);
  free(rgba);
  rgba = NULL;

  CHECK(smac_pcx_to_rgba32(&img, -2, &rgba, &rlen) == -1);
  CHECK(rgba == NULL);
  CHECK(smac_pcx_to_rgba32(&img, 256, &rgba, &rlen) == -1);
  CHECK(rgba == NULL);
  CHECK(smac_pcx_to_rgba32(NULL, -1, &rgba, &rlen) != 0);
  CHECK(rgba == NULL);

  smac_pcx_free(&img);
  img = (smac_pcx_image){0};
  memcpy(data + HEADER_SIZE, spanning_body, sizeof spanning_body);
  memmove(data + HEADER_SIZE + sizeof spanning_body,
          data + HEADER_SIZE + BODY_SIZE, TRAILER_SIZE);
  CHECK(smac_pcx_decode(data, HEADER_SIZE + sizeof spanning_body + TRAILER_SIZE,
                        &img) == 0);
  CHECK(img.width == 3 && img.height == 2 && img.pixels != NULL);
  CHECK(memcmp(img.pixels, spanning_pixels, sizeof spanning_pixels) == 0);
  result = 0;

cleanup:
  free(rgba);
  smac_pcx_free(&img);
  return result;
}

static int test_pcx_negative(void)
{
  static const struct {
    const char *name;
    size_t offset;
    uint8_t value;
    size_t body_size;
  } cases[] = {
    {"manufacturer", 0, 0, BODY_SIZE},
    {"version", 1, 4, BODY_SIZE},
    {"encoding", 2, 0, BODY_SIZE},
    {"bits per pixel", 3, 4, BODY_SIZE},
    {"planes", 65, 2, BODY_SIZE},
    {"reversed x bounds", 8, 9, BODY_SIZE},
    {"reversed y bounds", 10, 19, BODY_SIZE},
    {"short bytes per line", 66, 2, BODY_SIZE},
    {"missing palette marker", HEADER_SIZE + BODY_SIZE, 0, BODY_SIZE},
    {"zero run", HEADER_SIZE, 0xc0, BODY_SIZE},
    {"missing run value", HEADER_SIZE + 1, 0xc1, 2},
    {"missing final padding byte", HEADER_SIZE, 0x01, BODY_SIZE - 1}
  };
  uint8_t data[PCX_SIZE];
  smac_pcx_image img = {0};
  int result = 1;

  make_pcx(data);
  smac_pcx_free(NULL);
  CHECK(smac_pcx_decode(NULL, sizeof data, &img) != 0);
  CHECK(img.pixels == NULL);
  CHECK(smac_pcx_decode(data, sizeof data, NULL) != 0);
  CHECK(smac_pcx_decode(data, HEADER_SIZE + TRAILER_SIZE - 1, &img) != 0);
  CHECK(img.pixels == NULL);

  /* xmax = 4108 gives width 4099, with an even stride of 4100. */
  data[9] = 0x10;
  data[67] = 0x10;
  CHECK(smac_pcx_decode(data, sizeof data, &img) != 0);
  CHECK(img.pixels == NULL);

  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
    make_pcx(data);
    data[cases[i].offset] = cases[i].value;
    memmove(data + HEADER_SIZE + cases[i].body_size,
            data + HEADER_SIZE + BODY_SIZE, TRAILER_SIZE);
    size_t len = HEADER_SIZE + cases[i].body_size + TRAILER_SIZE;
    int status = smac_pcx_decode(data, len, &img);
    if (status == 0 || img.pixels != NULL) {
      fprintf(stderr, "PCX rejection failed for %s\n", cases[i].name);
      goto cleanup;
    }
  }

  make_pcx(data);
  /* Five bytes in the second row exceed the eight-byte plane. */
  data[HEADER_SIZE + 5] = 0xc5;
  memmove(data + HEADER_SIZE + BODY_SIZE - 1,
          data + HEADER_SIZE + BODY_SIZE, TRAILER_SIZE);
  CHECK(smac_pcx_decode(data, sizeof data - 1, &img) == -1);
  CHECK(img.pixels == NULL);

  make_pcx(data);
  /* Four bytes fill the second row, leaving the final literal unread. */
  data[HEADER_SIZE + 5] = 0xc4;
  CHECK(smac_pcx_decode(data, sizeof data, &img) == -1);
  CHECK(img.pixels == NULL);
  result = 0;

cleanup:
  smac_pcx_free(&img);
  return result;
}

static int test_pcx_extract_and_atlas(void)
{
  static const smac_pcx_rect boxes[] = {
    {1, 1, 6, 4}, {10, 2, 5, 5}, {1, 8, 2, 2}, {10, 10, 4, 4}
  };
  static const smac_pcx_rect invalid_rects[] = {
    {0, 0, 0, 1}, {0, 0, 1, 0}, {15, 0, 6, 1}, {65535, 0, 2, 1}
  };
  static const uint8_t original_palette[PALETTE_SIZE] = {
    [30] = 1, 2, 3, [3 * 253] = 4, 5, 6, [3 * 255] = 7, 8, 9
  };
  static const uint8_t palette_override[PALETTE_SIZE] = {
    [30] = 11, 22, 33, [3 * 253] = 44, 55, 66, [3 * 255] = 77, 88, 99
  };
  static const uint8_t transparent_pixel[4] = {0};
  smac_pcx_image img = {.width = 20, .height = 16};
  smac_pcx_rect cells[4] = {{0}, {0, 0, 1, 1}};
  uint8_t mask[32] = {0};
  uint8_t *rgba = NULL;
  size_t len = 0;
  size_t count = 0;
  int result = 1;

  size_t pixel_count = (size_t)img.width * img.height;
  img.pixels = malloc(pixel_count);
  CHECK(img.pixels != NULL);
  memset(img.pixels, 253, pixel_count);
  memcpy(img.palette, original_palette, sizeof img.palette);
  for (size_t i = 0; i < sizeof boxes / sizeof boxes[0]; ++i) {
    const smac_pcx_rect *box = &boxes[i];
    uint8_t *top = img.pixels + (size_t)(box->y - 1u) * img.width + box->x - 1u;
    memset(top, 254, box->width + 2u);
    for (size_t y = 1; y <= box->height; ++y) {
      uint8_t *row = top + y * img.width;
      row[0] = 254;
      row[box->width + 1u] = 254;
      if (i == 1u)
        memset(row + 1, 20, box->width);
    }
    if (i < 3u)
      memset(top + (box->height + 1u) * img.width, 254, box->width + 2u);
  }
  img.pixels[img.width + 1u] = 10;
  img.pixels[img.width + 3u] = 255;
  img.pixels[4u * img.width + 6u] = 10;

  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 4u, NULL, 0u, &count) == 0);
  CHECK(count == 2u);
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 4u, cells, 1u, &count) == 0);
  CHECK(count == 2u);
  CHECK(cells[0].x == 1u && cells[0].y == 1u &&
        cells[0].width == 6u && cells[0].height == 4u);
  CHECK(cells[1].x == 0u && cells[1].y == 0u &&
        cells[1].width == 1u && cells[1].height == 1u);
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 4u, cells, 4u, &count) == 0);
  CHECK(count == 2u);
  for (size_t i = 0; i < count; ++i) {
    CHECK(cells[i].x == boxes[i].x && cells[i].y == boxes[i].y &&
          cells[i].width == boxes[i].width && cells[i].height == boxes[i].height);
  }

  smac_pcx_mask_set(mask, 253u);
  smac_pcx_mask_set(mask, 255u);
  CHECK(smac_pcx_extract_rgba32(&img, &cells[0], palette_override, mask,
                               &rgba, &len) == 0);
  CHECK(rgba != NULL && len == 96u);
  for (size_t i = 0; i < len; i += 4u) {
    if (i == 0u || i == len - 4u) {
      CHECK(memcmp(rgba + i, palette_override + 30, 3) == 0);
      CHECK(rgba[i + 3u] == 255u);
    } else {
      CHECK(memcmp(rgba + i, transparent_pixel, sizeof transparent_pixel) == 0);
    }
  }
  CHECK(memcmp(img.palette, original_palette, sizeof img.palette) == 0);
  free(rgba);
  rgba = NULL;

  uint8_t dummy_byte = 0;
  uint8_t *sentinel_ptr = &dummy_byte;
  size_t sentinel_len = 123u;
  CHECK(smac_pcx_extract_rgba32(&img, &cells[0], NULL, NULL,
                               NULL, &sentinel_len) == -1);
  CHECK(sentinel_len == 123u);
  CHECK(smac_pcx_extract_rgba32(&img, &cells[0], NULL, NULL,
                               &sentinel_ptr, NULL) == -1);
  CHECK(sentinel_ptr == &dummy_byte);
  CHECK(smac_pcx_to_rgba32(&img, -1, NULL, &sentinel_len) == -1);
  CHECK(sentinel_len == 123u);
  CHECK(smac_pcx_to_rgba32(&img, -1, &sentinel_ptr, NULL) == -1);
  CHECK(sentinel_ptr == &dummy_byte);
  CHECK(smac_pcx_extract_rgba32(NULL, &cells[0], NULL, NULL, &rgba, &len) == -1);
  for (size_t i = 0; i < sizeof invalid_rects / sizeof invalid_rects[0]; ++i) {
    CHECK(smac_pcx_extract_rgba32(&img, &invalid_rects[i], NULL, NULL,
                                 &rgba, &len) == -1);
  }

  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 4u, NULL, 0u, NULL) == -1);
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 0u, 4u, NULL, 0u, &count) == -1);
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 0u, NULL, 0u, &count) == -1);
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 4u, NULL, 1u, &count) == -1);
  count = 2u;
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 19u, 4u, NULL, 0u, &count) == 0);
  CHECK(count == 0u);
  count = 2u;
  CHECK(smac_pcx_find_atlas_cells(&img, 254u, 4u, 15u, NULL, 0u, &count) == 0);
  CHECK(count == 0u);
  result = 0;

cleanup:
  free(rgba);
  smac_pcx_free(&img);
  return result;
}

static int has_pcx_suffix(const char *path)
{
  size_t len = strlen(path);
  if (len < 4)
    return 0;

  const char *suffix = path + len - 4;
  return suffix[0] == '.' &&
         (suffix[1] == 'p' || suffix[1] == 'P') &&
         (suffix[2] == 'c' || suffix[2] == 'C') &&
         (suffix[3] == 'x' || suffix[3] == 'X');
}

static uint64_t fnv64_byte(uint64_t hash, uint8_t byte)
{
  return (hash ^ byte) * UINT64_C(0x100000001b3);
}

static uint64_t fnv64_u16(uint64_t hash, uint16_t value)
{
  hash = fnv64_byte(hash, (uint8_t)value);
  return fnv64_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_rel_lower(const char *rel)
{
  uint64_t hash = UINT64_C(0xcbf29ce484222325);
  for (; *rel != '\0'; ++rel) {
    uint8_t byte = (uint8_t)*rel;
    if (byte >= 0x41u && byte <= 0x5au)
      byte = (uint8_t)(byte + 0x20u);
    hash = fnv64_byte(hash, byte);
  }
  return hash;
}

static const struct {
  uint64_t path_hash;
  size_t len;
  uint16_t width, height;
  size_t cells;
  uint64_t cells_hash;
} expected_atlases[] = {
  {UINT64_C(0x3e8f5efbfb5ed377),  88637u,  722u,  492u, 159u, UINT64_C(0x26987b91eb6e8ed4)},
  {UINT64_C(0x34d24b093d20dc88), 107782u,  800u,  600u,  47u, UINT64_C(0x512f78bd87f04251)},
  {UINT64_C(0xf2d1957bb36954fe), 108906u, 1024u,  768u,  55u, UINT64_C(0x1f45d5487777dd72)},
  {UINT64_C(0x344265f7e84bd0b8), 122762u,  800u,  600u,  47u, UINT64_C(0xc946d3ebe00043ad)},
  {UINT64_C(0xa1c9e44c83a86a5e), 125214u, 1024u,  768u,  41u, UINT64_C(0x9fc559a8d594af8c)},
  {UINT64_C(0xb174a81df0a7a2c1), 139929u, 1024u,  768u,  64u, UINT64_C(0xe8b88323ff04af78)},
  {UINT64_C(0x19baac6ae1d66d4e), 278454u,  818u, 1522u,  80u, UINT64_C(0xe0a6b2b379858dd5)},
  {UINT64_C(0x132112a6d33b1799), 354174u, 1024u,  768u, 113u, UINT64_C(0xafb9f8a1ff1de93f)}
};

enum { ATLAS_COUNT = sizeof expected_atlases / sizeof expected_atlases[0] };

static int test_corpus_file(smac_vfs *vfs, const char *rel, size_t pcx_count,
                            const uint8_t mask_253_255[32],
                            size_t seen[ATLAS_COUNT], size_t *atlas_cells_total)
{
  uint8_t *buf = NULL;
  size_t len = 0;
  smac_pcx_image img = {0};
  uint8_t *rgba = NULL;
  size_t rlen = 0;
  uint8_t *cell_rgba = NULL;
  size_t cell_len = 0;
  int result = 1;

  CHECK(smac_vfs_read_file(vfs, rel, 32u * 1024u * 1024u, &buf, &len) == 0);
  CHECK(smac_pcx_decode(buf, len, &img) == 0);
  CHECK(img.width > 0 && img.height > 0 && img.pixels != NULL);
  if (pcx_count <= 16u || pcx_count % 50u == 0) {
    CHECK(smac_pcx_to_rgba32(&img, 0, &rgba, &rlen) == 0);
    CHECK(rgba != NULL && rlen == (size_t)img.width * (size_t)img.height * 4u);
  }
  if (strchr(rel, '/') == NULL) {
    smac_pcx_rect all_cells[256];
    size_t cells = 0;
    CHECK(smac_pcx_find_atlas_cells(&img, 254u, 8u, 8u, all_cells, 256u, &cells) == 0);
    if (cells >= 40u) {
      uint64_t path_hash = hash_rel_lower(rel);
      size_t m = 0;
      while (m < ATLAS_COUNT && expected_atlases[m].path_hash != path_hash)
        ++m;
      CHECK(m < ATLAS_COUNT);
      CHECK(seen[m]++ == 0u);
      CHECK(len == expected_atlases[m].len &&
            img.width == expected_atlases[m].width &&
            img.height == expected_atlases[m].height &&
            cells <= 256u && cells == expected_atlases[m].cells);
      uint64_t cells_hash = UINT64_C(0xcbf29ce484222325);
      for (size_t i = 0; i < cells; ++i) {
        cells_hash = fnv64_u16(cells_hash, all_cells[i].x);
        cells_hash = fnv64_u16(cells_hash, all_cells[i].y);
        cells_hash = fnv64_u16(cells_hash, all_cells[i].width);
        cells_hash = fnv64_u16(cells_hash, all_cells[i].height);
      }
      CHECK(cells_hash == expected_atlases[m].cells_hash);
      *atlas_cells_total += cells;
      const smac_pcx_rect first_cell = all_cells[0];
      CHECK(smac_pcx_extract_rgba32(&img, &first_cell, NULL, mask_253_255,
                                   &cell_rgba, &cell_len) == 0);
      CHECK(cell_rgba != NULL &&
            cell_len == (size_t)first_cell.width * first_cell.height * 4u);
      for (size_t row = 0; row < first_cell.height; ++row) {
        for (size_t col = 0; col < first_cell.width; ++col) {
          uint8_t idx = img.pixels[(first_cell.y + row) * img.width +
                                   first_cell.x + col];
          const uint8_t *pixel = cell_rgba + (row * first_cell.width + col) * 4u;
          if (idx == 253u || idx == 255u) {
            CHECK(pixel[0] == 0u && pixel[1] == 0u &&
                  pixel[2] == 0u && pixel[3] == 0u);
          } else {
            CHECK(memcmp(pixel, img.palette + idx * 3u, 3u) == 0 &&
                  pixel[3] == 255u);
          }
        }
      }
    }
  }
  result = 0;

cleanup:
  free(cell_rgba);
  free(rgba);
  smac_pcx_free(&img);
  free(buf);
  return result;
}

static int test_owner_pcx_corpus(void)
{
  const char *owner_dir = getenv("SMAC_OWNER_DIR");
  if (!owner_dir || !owner_dir[0])
    return 0;

  smac_vfs *vfs = smac_vfs_open(owner_dir, NULL);
  size_t pcx_count = 0;
  size_t seen[ATLAS_COUNT] = {0};
  size_t atlas_cells_total = 0;
  uint8_t mask_253_255[32] = {0};
  int result = 1;

  CHECK(vfs != NULL);
  smac_pcx_mask_set(mask_253_255, 253u);
  smac_pcx_mask_set(mask_253_255, 255u);
  size_t count = smac_vfs_count(vfs);
  for (size_t i = 0; i < count; ++i) {
    const char *rel = smac_vfs_entry_path(vfs, i);
    CHECK(rel != NULL);
    if (!has_pcx_suffix(rel))
      continue;

    ++pcx_count;
    if (test_corpus_file(vfs, rel, pcx_count, mask_253_255,
                         seen, &atlas_cells_total) != 0) {
      fprintf(stderr, "PCX corpus entry failed: %s\n", rel);
      goto cleanup;
    }
  }
  if (pcx_count != 760u)
    fprintf(stderr, "Found %zu PCX files in the owner corpus\n", pcx_count);
  CHECK(pcx_count == 760u);
  for (size_t m = 0; m < ATLAS_COUNT; ++m)
    CHECK(seen[m] == 1u);
  CHECK(atlas_cells_total == 606u);
  result = 0;

cleanup:
  if (vfs != NULL)
    smac_vfs_close(vfs);
  return result;
}

int main(void)
{
  const char *component = smac_fmt_component();
  CHECK(component != NULL && strcmp(component, "fmt") == 0);
  CHECK(test_pcx_synthetic() == 0);
  CHECK(test_pcx_negative() == 0);
  CHECK(test_pcx_extract_and_atlas() == 0);
  CHECK(test_owner_pcx_corpus() == 0);
  return EXIT_SUCCESS;

cleanup:
  return EXIT_FAILURE;
}
