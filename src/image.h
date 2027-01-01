#pragma once

#include "bigeye_error.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct Image {
  int width;
  int height;
  uint8_t *pixels; // RGBA32, 4 bytes per pixel
} Image;

BigEyeError *image_load(const char *path, Image *image);
void image_free(Image *image);
