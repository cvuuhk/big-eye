#include "decoders.h"
#include "file_data.h"

#include <stdlib.h>
#include <webp/decode.h>

ImageLoadResult image_decode_webp(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }

  int width = 0;
  int height = 0;
  if (!WebPGetInfo(file_result.file.bytes, file_result.file.length, &width, &height)) {
    result.error = bigeye_error_create("failed to decode WebP header");
    file_data_free(&file_result.file);
    return result;
  }
  if (width <= 0 || height <= 0) {
    result.error = bigeye_error_create("invalid WebP dimensions");
    file_data_free(&file_result.file);
    return result;
  }

  const size_t pixel_count = (size_t)width * (size_t)height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("WebP image too large");
    file_data_free(&file_result.file);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    file_data_free(&file_result.file);
    return result;
  }

  if (WebPDecodeRGBAInto(file_result.file.bytes, file_result.file.length, pixels, pixel_count * 4, width * 4) == nullptr) {
    result.error = bigeye_error_create("failed to decode WebP image");
    free(pixels);
    file_data_free(&file_result.file);
    return result;
  }

  file_data_free(&file_result.file);
  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
