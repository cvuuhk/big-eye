#include "image.h"

#include <png.h>
#include <stdlib.h>

ImageLoadResult image_load(const char *path) {
  ImageLoadResult result = {};

  png_image png = {.version = PNG_IMAGE_VERSION};
  if (!png_image_begin_read_from_file(&png, path)) {
    result.error = bigeye_error_create(png.message);
    png_image_free(&png);
    return result;
  }

  png.format = PNG_FORMAT_RGBA;
  uint8_t *pixels = malloc(PNG_IMAGE_SIZE(png));
  if (pixels == nullptr) {
    png_image_free(&png);
    result.error = bigeye_error_create("out of memory");
    return result;
  }

  if (!png_image_finish_read(&png, nullptr, pixels, 0, nullptr)) {
    result.error = bigeye_error_create(png.message);
    free(pixels);
    png_image_free(&png);
    return result;
  }

  result.success = true;
  result.image.width = (int)png.width;
  result.image.height = (int)png.height;
  result.image.pixels = pixels;
  png_image_free(&png);
  return result;
}

void image_free(Image *image) {
  free(image->pixels);
  *image = (Image){};
}
