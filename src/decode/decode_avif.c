#include "decoders.h"

#include <avif/avif.h>
#include <stdlib.h>
#include <string.h>

ImageLoadResult image_decode_avif(const char *path) {
  ImageLoadResult result = {};

  avifDecoder *decoder = avifDecoderCreate();
  if (decoder == nullptr) {
    result.error = bigeye_error_create("failed to create AVIF decoder");
    return result;
  }

  avifResult status = avifDecoderSetIOFile(decoder, path);
  if (status != AVIF_RESULT_OK) {
    result.error = bigeye_error_create(avifResultToString(status));
    avifDecoderDestroy(decoder);
    return result;
  }
  status = avifDecoderParse(decoder);
  if (status != AVIF_RESULT_OK) {
    result.error = bigeye_error_create(avifResultToString(status));
    avifDecoderDestroy(decoder);
    return result;
  }
  status = avifDecoderNextImage(decoder);
  if (status != AVIF_RESULT_OK) {
    result.error = bigeye_error_create(avifResultToString(status));
    avifDecoderDestroy(decoder);
    return result;
  }

  const avifImage *image = decoder->image;
  if (image == nullptr || image->width == 0 || image->height == 0 || image->width > 65536 || image->height > 65536) {
    result.error = bigeye_error_create("invalid AVIF dimensions");
    avifDecoderDestroy(decoder);
    return result;
  }

  avifRGBImage rgb = {};
  avifRGBImageSetDefaults(&rgb, image);
  rgb.depth = 8;
  rgb.format = AVIF_RGB_FORMAT_RGBA;
  status = avifRGBImageAllocatePixels(&rgb);
  if (status != AVIF_RESULT_OK) {
    result.error = bigeye_error_create(avifResultToString(status));
    avifDecoderDestroy(decoder);
    return result;
  }
  status = avifImageYUVToRGB(image, &rgb);
  if (status != AVIF_RESULT_OK) {
    result.error = bigeye_error_create(avifResultToString(status));
    avifRGBImageFreePixels(&rgb);
    avifDecoderDestroy(decoder);
    return result;
  }

  const size_t row_bytes = (size_t)rgb.width * 4;
  const size_t pixel_count = (size_t)rgb.width * (size_t)rgb.height;
  if (row_bytes / 4 != rgb.width || pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("AVIF image too large");
    avifRGBImageFreePixels(&rgb);
    avifDecoderDestroy(decoder);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    avifRGBImageFreePixels(&rgb);
    avifDecoderDestroy(decoder);
    return result;
  }
  const int width = (int)rgb.width;
  const int height = (int)rgb.height;
  for (int y = 0; y < height; ++y) { memcpy(pixels + (size_t)y * row_bytes, rgb.pixels + (size_t)y * rgb.rowBytes, row_bytes); }
  avifRGBImageFreePixels(&rgb);
  avifDecoderDestroy(decoder);

  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
