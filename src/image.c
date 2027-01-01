#include "image.h"

#include <png.h>
#include <stdlib.h>

BigEyeError *image_load(const char *path, Image *image) {
  *image = (Image){};

  png_image png = {.version = PNG_IMAGE_VERSION};
  if (!png_image_begin_read_from_file(&png, path)) {
    BigEyeError *error = bigeye_error_create(png.message);
    png_image_free(&png);
    return error;
  }

  png.format = PNG_FORMAT_RGBA;
  uint8_t *pixels = malloc(PNG_IMAGE_SIZE(png));
  if (pixels == nullptr) {
    png_image_free(&png);
    return bigeye_error_create("out of memory");
  }

  if (!png_image_finish_read(&png, nullptr, pixels, 0, nullptr)) {
    BigEyeError *error = bigeye_error_create(png.message);
    free(pixels);
    png_image_free(&png);
    return error;
  }

  image->width = (int)png.width;
  image->height = (int)png.height;
  image->pixels = pixels;
  png_image_free(&png);
  return nullptr;
}

void image_free(Image *image) {
  free(image->pixels);
  *image = (Image){};
}
