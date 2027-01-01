#include "image.h"

#include "decoders.h"

#include <stdlib.h>
#include <string.h>

#define ARRAY_LEN(array) (sizeof(array) / sizeof((array)[0]))

static const char *const PNG_EXTENSIONS[] = {"png"};
static const char *const JPEG_EXTENSIONS[] = {"jpg", "jpeg", "jpe", "jfif"};
static const char *const JPEG_XL_EXTENSIONS[] = {"jxl"};
static const char *const JPEG_2000_EXTENSIONS[] = {"jp2", "j2k", "j2c", "jpx", "jpf"};
static const char *const TIFF_EXTENSIONS[] = {"tif", "tiff"};
static const char *const WEBP_EXTENSIONS[] = {"webp"};
static const char *const GIF_EXTENSIONS[] = {"gif"};
static const char *const BMP_EXTENSIONS[] = {"bmp", "dib"};
static const char *const TGA_EXTENSIONS[] = {"tga", "targa", "icb", "vda", "vst"};
static const char *const HEIF_EXTENSIONS[] = {"heif", "heic", "hif"};
static const char *const AVIF_EXTENSIONS[] = {"avif", "avifs"};
static const char *const SVG_EXTENSIONS[] = {"svg", "svgz"};

static const ImageFormatInfo FORMATS[IMAGE_FORMAT_COUNT] = {
    [IMAGE_FORMAT_PNG] = {.format = IMAGE_FORMAT_PNG,
                          .name = "PNG",
                          .extensions = PNG_EXTENSIONS,
                          .extension_count = ARRAY_LEN(PNG_EXTENSIONS)},
    [IMAGE_FORMAT_JPEG] = {.format = IMAGE_FORMAT_JPEG,
                           .name = "JPEG",
                           .extensions = JPEG_EXTENSIONS,
                           .extension_count = ARRAY_LEN(JPEG_EXTENSIONS)},
    [IMAGE_FORMAT_JPEG_XL] = {.format = IMAGE_FORMAT_JPEG_XL,
                              .name = "JPEG XL",
                              .extensions = JPEG_XL_EXTENSIONS,
                              .extension_count = ARRAY_LEN(JPEG_XL_EXTENSIONS)},
    [IMAGE_FORMAT_JPEG_2000] = {.format = IMAGE_FORMAT_JPEG_2000,
                                .name = "JPEG 2000",
                                .extensions = JPEG_2000_EXTENSIONS,
                                .extension_count = ARRAY_LEN(JPEG_2000_EXTENSIONS)},
    [IMAGE_FORMAT_TIFF] = {.format = IMAGE_FORMAT_TIFF,
                           .name = "TIFF",
                           .extensions = TIFF_EXTENSIONS,
                           .extension_count = ARRAY_LEN(TIFF_EXTENSIONS)},
    [IMAGE_FORMAT_WEBP] = {.format = IMAGE_FORMAT_WEBP,
                           .name = "WebP",
                           .extensions = WEBP_EXTENSIONS,
                           .extension_count = ARRAY_LEN(WEBP_EXTENSIONS)},
    [IMAGE_FORMAT_GIF] = {.format = IMAGE_FORMAT_GIF,
                          .name = "GIF",
                          .extensions = GIF_EXTENSIONS,
                          .extension_count = ARRAY_LEN(GIF_EXTENSIONS)},
    [IMAGE_FORMAT_BMP] = {.format = IMAGE_FORMAT_BMP,
                          .name = "BMP",
                          .extensions = BMP_EXTENSIONS,
                          .extension_count = ARRAY_LEN(BMP_EXTENSIONS)},
    [IMAGE_FORMAT_TGA] = {.format = IMAGE_FORMAT_TGA,
                          .name = "TGA",
                          .extensions = TGA_EXTENSIONS,
                          .extension_count = ARRAY_LEN(TGA_EXTENSIONS)},
    [IMAGE_FORMAT_HEIF] = {.format = IMAGE_FORMAT_HEIF,
                           .name = "HEIF",
                           .extensions = HEIF_EXTENSIONS,
                           .extension_count = ARRAY_LEN(HEIF_EXTENSIONS)},
    [IMAGE_FORMAT_AVIF] = {.format = IMAGE_FORMAT_AVIF,
                           .name = "AVIF",
                           .extensions = AVIF_EXTENSIONS,
                           .extension_count = ARRAY_LEN(AVIF_EXTENSIONS)},
    [IMAGE_FORMAT_SVG] = {.format = IMAGE_FORMAT_SVG,
                          .name = "SVG",
                          .extensions = SVG_EXTENSIONS,
                          .extension_count = ARRAY_LEN(SVG_EXTENSIONS)},
};

static char lower_char(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c; }

static bool extension_equals(const char *extension, const char *candidate) {
  const size_t extension_length = strlen(extension);
  if (extension_length != strlen(candidate)) { return false; }
  for (size_t i = 0; i < extension_length; ++i) {
    if (lower_char(extension[i]) != lower_char(candidate[i])) { return false; }
  }
  return true;
}

const ImageFormatInfo *image_format_info(ImageFormat format) {
  if (format < 0 || format >= IMAGE_FORMAT_COUNT) { return nullptr; }
  return &FORMATS[format];
}

bool image_format_from_path(const char *path, ImageFormat *format) {
  const char *slash = strrchr(path, '/');
  const char *filename = slash == nullptr ? path : slash + 1;
  const char *dot = strrchr(filename, '.');
  if (dot == nullptr || dot[1] == '\0') { return false; }
  const char *extension = dot + 1;

  for (size_t i = 0; i < IMAGE_FORMAT_COUNT; ++i) {
    const ImageFormatInfo *info = &FORMATS[i];
    for (size_t j = 0; j < info->extension_count; ++j) {
      if (extension_equals(extension, info->extensions[j])) {
        if (format != nullptr) { *format = info->format; }
        return true;
      }
    }
  }
  return false;
}

ImageLoadResult image_load(const char *path) {
  ImageFormat format = IMAGE_FORMAT_PNG;
  if (!image_format_from_path(path, &format)) {
    ImageLoadResult result = {};
    result.error = bigeye_error_create("unsupported image format");
    return result;
  }

  switch (format) {
  case IMAGE_FORMAT_PNG: return image_decode_png(path);
  case IMAGE_FORMAT_JPEG: return image_decode_jpeg(path);
  case IMAGE_FORMAT_JPEG_XL: return image_decode_jpeg_xl(path);
  case IMAGE_FORMAT_JPEG_2000: return image_decode_jpeg_2000(path);
  case IMAGE_FORMAT_TIFF: return image_decode_tiff(path);
  case IMAGE_FORMAT_WEBP: return image_decode_webp(path);
  case IMAGE_FORMAT_GIF: return image_decode_gif(path);
  case IMAGE_FORMAT_BMP: return image_decode_bmp(path);
  case IMAGE_FORMAT_TGA: return image_decode_tga(path);
  case IMAGE_FORMAT_HEIF: return image_decode_heif(path);
  case IMAGE_FORMAT_AVIF: return image_decode_avif(path);
  case IMAGE_FORMAT_SVG: return image_decode_svg(path);
  case IMAGE_FORMAT_COUNT: break;
  }

  ImageLoadResult result = {};
  result.error = bigeye_error_create("unsupported image format");
  return result;
}

void image_free(Image *image) {
  free(image->pixels);
  *image = (Image){};
}
