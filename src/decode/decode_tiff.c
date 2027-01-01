#include "decoders.h"

#include <stdint.h>
#include <stdlib.h>
#include <tiffio.h>

ImageLoadResult image_decode_tiff(const char *path) {
  ImageLoadResult result = {};

  TIFF *tiff = TIFFOpen(path, "r");
  if (tiff == nullptr) {
    result.error = bigeye_error_create("failed to open TIFF image");
    return result;
  }

  uint32_t width = 0;
  uint32_t height = 0;
  if (!TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &width) || !TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &height) || width == 0 ||
      height == 0) {
    result.error = bigeye_error_create("invalid TIFF dimensions");
    TIFFClose(tiff);
    return result;
  }

  const size_t pixel_count = (size_t)width * (size_t)height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("TIFF image too large");
    TIFFClose(tiff);
    return result;
  }

  uint32_t *raster = malloc(pixel_count * sizeof(uint32_t));
  if (raster == nullptr) {
    result.error = bigeye_error_create("out of memory");
    TIFFClose(tiff);
    return result;
  }

  if (!TIFFReadRGBAImageOriented(tiff, width, height, raster, ORIENTATION_TOPLEFT, 0)) {
    result.error = bigeye_error_create("failed to decode TIFF image");
    free(raster);
    TIFFClose(tiff);
    return result;
  }
  TIFFClose(tiff);

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    free(raster);
    return result;
  }

  for (size_t i = 0; i < pixel_count; ++i) {
    const uint32_t value = raster[i];
    pixels[i * 4 + 0] = (uint8_t)TIFFGetR(value);
    pixels[i * 4 + 1] = (uint8_t)TIFFGetG(value);
    pixels[i * 4 + 2] = (uint8_t)TIFFGetB(value);
    pixels[i * 4 + 3] = (uint8_t)TIFFGetA(value);
  }
  free(raster);

  result.success = true;
  result.image.width = (int)width;
  result.image.height = (int)height;
  result.image.pixels = pixels;
  return result;
}
