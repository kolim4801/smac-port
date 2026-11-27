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
  CHECK(smac_pcx_to_rgba32(&img, -1, NULL, &rlen) != 0);
  CHECK(smac_pcx_to_rgba32(&img, -1, &rgba, NULL) != 0);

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

static int test_corpus_file(smac_vfs *vfs, const char *rel, size_t pcx_count)
{
  uint8_t *buf = NULL;
  size_t len = 0;
  smac_pcx_image img = {0};
  uint8_t *rgba = NULL;
  size_t rlen = 0;
  int result = 1;

  CHECK(smac_vfs_read_file(vfs, rel, 32u * 1024u * 1024u, &buf, &len) == 0);
  CHECK(smac_pcx_decode(buf, len, &img) == 0);
  CHECK(img.width > 0 && img.height > 0 && img.pixels != NULL);
  if (pcx_count <= 16u || pcx_count % 50u == 0) {
    CHECK(smac_pcx_to_rgba32(&img, 0, &rgba, &rlen) == 0);
    CHECK(rgba != NULL && rlen == (size_t)img.width * (size_t)img.height * 4u);
  }
  result = 0;

cleanup:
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
  int result = 1;

  CHECK(vfs != NULL);
  size_t count = smac_vfs_count(vfs);
  for (size_t i = 0; i < count; ++i) {
    const char *rel = smac_vfs_entry_path(vfs, i);
    CHECK(rel != NULL);
    if (!has_pcx_suffix(rel))
      continue;

    ++pcx_count;
    if (test_corpus_file(vfs, rel, pcx_count) != 0) {
      fprintf(stderr, "PCX corpus entry failed: %s\n", rel);
      goto cleanup;
    }
  }
  if (pcx_count != 760u)
    fprintf(stderr, "Found %zu PCX files in the owner corpus\n", pcx_count);
  CHECK(pcx_count == 760u);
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
  CHECK(test_owner_pcx_corpus() == 0);
  return EXIT_SUCCESS;

cleanup:
  return EXIT_FAILURE;
}
