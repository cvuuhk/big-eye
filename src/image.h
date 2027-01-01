#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Image {
  int width;
  int height;
  uint8_t *pixels; // RGBA32, 4 bytes per pixel
} Image;

bool image_load(const char *path, Image *image, char *error, size_t error_size);
void image_free(Image *image);
