#include "image.h"

#include "decoders.h"

#include <stdio.h>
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

static bool format_from_extension(const char *path, ImageFormat *format) {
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

static uint32_t read_be32(const uint8_t *data) {
  return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | (uint32_t)data[3];
}

static uint16_t read_le16(const uint8_t *data) { return (uint16_t)(data[0] | ((uint16_t)data[1] << 8)); }

static bool has_signature(const uint8_t *data, size_t size, const uint8_t *signature, size_t signature_size) {
  return size >= signature_size && memcmp(data, signature, signature_size) == 0;
}

static bool contains_svg_tag(const uint8_t *data, size_t size) {
  const size_t limit = size < 4096 ? size : 4096;
  for (size_t i = 0; i + 4 <= limit; ++i) {
    if (lower_char((char)data[i]) == '<' && lower_char((char)data[i + 1]) == 's' && lower_char((char)data[i + 2]) == 'v' &&
        lower_char((char)data[i + 3]) == 'g') {
      return true;
    }
  }
  return false;
}

static bool detect_isobmff_format(const uint8_t *data, size_t size, ImageFormat *format) {
  if (size < 12 || memcmp(data + 4, "ftyp", 4) != 0) { return false; }

  const uint32_t box_size = read_be32(data);
  const size_t limit = box_size >= 16 && (size_t)box_size <= size ? (size_t)box_size : size;
  bool is_avif = false;
  bool is_heif = false;
  for (size_t offset = 8; offset + 4 <= limit; offset += 4) {
    if (offset == 12) { continue; }
    const uint8_t *brand = data + offset;
    if (memcmp(brand, "avif", 4) == 0 || memcmp(brand, "avis", 4) == 0) { is_avif = true; }
    if (memcmp(brand, "heic", 4) == 0 || memcmp(brand, "heix", 4) == 0 || memcmp(brand, "hevc", 4) == 0 ||
        memcmp(brand, "hevx", 4) == 0 || memcmp(brand, "heim", 4) == 0 || memcmp(brand, "heis", 4) == 0 ||
        memcmp(brand, "hevm", 4) == 0 || memcmp(brand, "hevs", 4) == 0 || memcmp(brand, "mif1", 4) == 0 ||
        memcmp(brand, "msf1", 4) == 0) {
      is_heif = true;
    }
  }
  if (is_avif) {
    if (format != nullptr) { *format = IMAGE_FORMAT_AVIF; }
    return true;
  }
  if (is_heif) {
    if (format != nullptr) { *format = IMAGE_FORMAT_HEIF; }
    return true;
  }
  return false;
}

static bool looks_like_tga(const uint8_t *data, size_t size) {
  if (size < 18) { return false; }
  const uint8_t color_map_type = data[1];
  const uint8_t image_type = data[2];
  if (color_map_type > 1) { return false; }
  if (image_type != 1 && image_type != 2 && image_type != 3 && image_type != 9 && image_type != 10 && image_type != 11) {
    return false;
  }
  const uint16_t color_map_length = read_le16(data + 5);
  const uint8_t color_map_depth = data[7];
  if (color_map_type == 0 && (color_map_length != 0 || color_map_depth != 0)) { return false; }
  if (color_map_type == 1 && (color_map_length == 0 || (color_map_depth != 15 && color_map_depth != 16 && color_map_depth != 24 &&
                                                        color_map_depth != 32))) {
    return false;
  }
  if (read_le16(data + 12) == 0 || read_le16(data + 14) == 0) { return false; }
  const uint8_t bpp = data[16];
  if (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) { return false; }
  return (data[17] & 0xC0) == 0;
}

static bool detect_format_from_header(const uint8_t *data, size_t size, ImageFormat *format) {
  static const uint8_t PNG_SIGNATURE[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  static const uint8_t JPEG_SIGNATURE[] = {0xFF, 0xD8, 0xFF};
  static const uint8_t JXL_CONTAINER_SIGNATURE[] = {0x00, 0x00, 0x00, 0x0C, 'J', 'X', 'L', ' ', 0x0D, 0x0A, 0x87, 0x0A};
  static const uint8_t JXL_CODESTREAM_SIGNATURE[] = {0xFF, 0x0A};
  static const uint8_t JP2_SIGNATURE[] = {0x00, 0x00, 0x00, 0x0C, 'j', 'P', ' ', ' ', 0x0D, 0x0A, 0x87, 0x0A};
  static const uint8_t J2K_SIGNATURE[] = {0xFF, 0x4F, 0xFF, 0x51};
  static const uint8_t TIFF_LE_SIGNATURE[] = {'I', 'I', 0x2A, 0x00};
  static const uint8_t TIFF_BE_SIGNATURE[] = {'M', 'M', 0x00, 0x2A};
  static const uint8_t BIGTIFF_LE_SIGNATURE[] = {'I', 'I', 0x2B, 0x00};
  static const uint8_t BIGTIFF_BE_SIGNATURE[] = {'M', 'M', 0x00, 0x2B};
  static const uint8_t GIF87_SIGNATURE[] = {'G', 'I', 'F', '8', '7', 'a'};
  static const uint8_t GIF89_SIGNATURE[] = {'G', 'I', 'F', '8', '9', 'a'};

  ImageFormat detected = IMAGE_FORMAT_COUNT;
  if (has_signature(data, size, PNG_SIGNATURE, sizeof(PNG_SIGNATURE))) {
    detected = IMAGE_FORMAT_PNG;
  } else if (has_signature(data, size, JPEG_SIGNATURE, sizeof(JPEG_SIGNATURE))) {
    detected = IMAGE_FORMAT_JPEG;
  } else if (has_signature(data, size, JXL_CONTAINER_SIGNATURE, sizeof(JXL_CONTAINER_SIGNATURE)) ||
             has_signature(data, size, JXL_CODESTREAM_SIGNATURE, sizeof(JXL_CODESTREAM_SIGNATURE))) {
    detected = IMAGE_FORMAT_JPEG_XL;
  } else if (has_signature(data, size, JP2_SIGNATURE, sizeof(JP2_SIGNATURE)) ||
             has_signature(data, size, J2K_SIGNATURE, sizeof(J2K_SIGNATURE))) {
    detected = IMAGE_FORMAT_JPEG_2000;
  } else if (has_signature(data, size, TIFF_LE_SIGNATURE, sizeof(TIFF_LE_SIGNATURE)) ||
             has_signature(data, size, TIFF_BE_SIGNATURE, sizeof(TIFF_BE_SIGNATURE)) ||
             has_signature(data, size, BIGTIFF_LE_SIGNATURE, sizeof(BIGTIFF_LE_SIGNATURE)) ||
             has_signature(data, size, BIGTIFF_BE_SIGNATURE, sizeof(BIGTIFF_BE_SIGNATURE))) {
    detected = IMAGE_FORMAT_TIFF;
  } else if (size >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0) {
    detected = IMAGE_FORMAT_WEBP;
  } else if (has_signature(data, size, GIF87_SIGNATURE, sizeof(GIF87_SIGNATURE)) ||
             has_signature(data, size, GIF89_SIGNATURE, sizeof(GIF89_SIGNATURE))) {
    detected = IMAGE_FORMAT_GIF;
  } else if (has_signature(data, size, (const uint8_t *)"BM", 2)) {
    detected = IMAGE_FORMAT_BMP;
  } else if (detect_isobmff_format(data, size, &detected)) {
    // detected above
  } else if (contains_svg_tag(data, size)) {
    detected = IMAGE_FORMAT_SVG;
  } else if (looks_like_tga(data, size)) {
    detected = IMAGE_FORMAT_TGA;
  }

  if (detected == IMAGE_FORMAT_COUNT) { return false; }
  if (format != nullptr) { *format = detected; }
  return true;
}

bool image_format_from_path(const char *path, ImageFormat *format) {
  FILE *file = fopen(path, "rb");
  if (file != nullptr) {
    uint8_t header[4096];
    const size_t size = fread(header, 1, sizeof(header), file);
    fclose(file);
    if (detect_format_from_header(header, size, format)) { return true; }
  }
  return format_from_extension(path, format);
}

ImageLoadResult image_load(const char *path) {
  ImageFormat format = IMAGE_FORMAT_COUNT;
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
