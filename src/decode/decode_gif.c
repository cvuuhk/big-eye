#include "decoders.h"
#include "file_data.h"

#include <nsgif.h>
#include <stdlib.h>
#include <string.h>

static nsgif_bitmap_t *gif_bitmap_create(int width, int height) { return calloc((size_t)width * (size_t)height, 4); }

static void gif_bitmap_destroy(nsgif_bitmap_t *bitmap) { free(bitmap); }

static uint8_t *gif_bitmap_get_buffer(nsgif_bitmap_t *bitmap) { return bitmap; }

static void gif_bitmap_set_opaque(nsgif_bitmap_t *bitmap, bool opaque) {
  (void)bitmap;
  (void)opaque;
}

static bool gif_bitmap_test_opaque(nsgif_bitmap_t *bitmap) {
  (void)bitmap;
  return false;
}

static void gif_bitmap_modified(nsgif_bitmap_t *bitmap) { (void)bitmap; }

ImageLoadResult image_decode_gif(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }

  const nsgif_bitmap_cb_vt callbacks = {
      .create = gif_bitmap_create,
      .destroy = gif_bitmap_destroy,
      .get_buffer = gif_bitmap_get_buffer,
      .set_opaque = gif_bitmap_set_opaque,
      .test_opaque = gif_bitmap_test_opaque,
      .modified = gif_bitmap_modified,
      .get_rowspan = nullptr,
  };

  nsgif_t *gif = nullptr;
  if (nsgif_create(&callbacks, NSGIF_BITMAP_FMT_R8G8B8A8, &gif) != NSGIF_OK) {
    result.error = bigeye_error_create("failed to initialize GIF decoder");
    file_data_free(&file_result.file);
    return result;
  }

  if (nsgif_data_scan(gif, file_result.file.length, file_result.file.bytes) != NSGIF_OK) {
    result.error = bigeye_error_create("failed to read GIF image");
    nsgif_destroy(gif);
    file_data_free(&file_result.file);
    return result;
  }
  nsgif_data_complete(gif);

  const nsgif_info_t *info = nsgif_get_info(gif);
  nsgif_bitmap_t *bitmap = nullptr;
  if (info == nullptr || info->width == 0 || info->height == 0 || nsgif_frame_decode(gif, 0, &bitmap) != NSGIF_OK ||
      bitmap == nullptr) {
    result.error = bigeye_error_create("failed to decode GIF image");
    nsgif_destroy(gif);
    file_data_free(&file_result.file);
    return result;
  }

  const size_t pixel_count = (size_t)info->width * (size_t)info->height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("GIF image too large");
    nsgif_destroy(gif);
    file_data_free(&file_result.file);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    nsgif_destroy(gif);
    file_data_free(&file_result.file);
    return result;
  }
  const int width = (int)info->width;
  const int height = (int)info->height;
  memcpy(pixels, gif_bitmap_get_buffer(bitmap), pixel_count * 4);

  nsgif_destroy(gif);
  file_data_free(&file_result.file);
  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
