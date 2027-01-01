#pragma once

#include "bigeye_error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum ImageFormat {
  IMAGE_FORMAT_PNG,
  IMAGE_FORMAT_JPEG,
  IMAGE_FORMAT_JPEG_XL,
  IMAGE_FORMAT_JPEG_2000,
  IMAGE_FORMAT_TIFF,
  IMAGE_FORMAT_WEBP,
  IMAGE_FORMAT_GIF,
  IMAGE_FORMAT_BMP,
  IMAGE_FORMAT_TGA,
  IMAGE_FORMAT_HEIF,
  IMAGE_FORMAT_AVIF,
  IMAGE_FORMAT_SVG,
  IMAGE_FORMAT_COUNT
} ImageFormat;

typedef struct ImageFormatInfo {
  ImageFormat format;
  const char *name;
  const char *const *extensions;
  size_t extension_count;
} ImageFormatInfo;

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

const ImageFormatInfo *image_format_info(ImageFormat format);
bool image_format_from_path(const char *path, ImageFormat *format);
ImageLoadResult image_load(const char *path);
void image_free(Image *image);
