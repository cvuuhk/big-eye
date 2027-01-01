#pragma once

#include "bigeye_error.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct Image {
  int width;
  int height;
  uint8_t *pixels; // RGBA32, 4 bytes per pixel
} Image;

typedef struct ImageLoadResult {
  bool success;
  union {
    Image image;
    BigEyeError *error;
  };
} ImageLoadResult;

ImageLoadResult image_load(const char *path);
void image_free(Image *image);
