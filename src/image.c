#include "image.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>

static void set_error(char *error, size_t error_size, const char *message) {
  if (error != nullptr && error_size > 0) { snprintf(error, error_size, "%s", message); }
}

bool image_load(const char *path, Image *image, char *error, size_t error_size) {
  *image = (Image){};

  png_image png = { .version = PNG_IMAGE_VERSION };
  if (!png_image_begin_read_from_file(&png, path)) {
    set_error(error, error_size, png.message);
    png_image_free(&png);
    return false;
  }

  png.format = PNG_FORMAT_RGBA;
  uint8_t *pixels = malloc(PNG_IMAGE_SIZE(png));
  if (pixels == nullptr) {
    set_error(error, error_size, "out of memory");
    png_image_free(&png);
    return false;
  }

  if (!png_image_finish_read(&png, nullptr, pixels, 0, nullptr)) {
    set_error(error, error_size, png.message);
    free(pixels);
    png_image_free(&png);
    return false;
  }

  image->width = (int)png.width;
  image->height = (int)png.height;
  image->pixels = pixels;
  png_image_free(&png);
  return true;
}

void image_free(Image *image) {
  free(image->pixels);
  *image = (Image){};
}
