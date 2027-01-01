#include "decoders.h"
#include "file_data.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_u16(const uint8_t *data) { return (uint16_t)(data[0] | ((uint16_t)data[1] << 8)); }

static uint8_t scale5(uint16_t value) { return (uint8_t)((value * 255u) / 31u); }

static bool tga_convert_pixel(const uint8_t *source, size_t source_size, size_t *consumed, size_t bpp, bool grayscale,
                              const uint8_t *palette, size_t palette_count, uint8_t *rgba) {
  if (bpp == 32) {
    if (source_size < 4) { return false; }
    rgba[0] = source[2];
    rgba[1] = source[1];
    rgba[2] = source[0];
    rgba[3] = source[3];
    *consumed = 4;
    return true;
  }
  if (bpp == 24) {
    if (source_size < 3) { return false; }
    rgba[0] = source[2];
    rgba[1] = source[1];
    rgba[2] = source[0];
    rgba[3] = 255;
    *consumed = 3;
    return true;
  }
  if (bpp == 16) {
    if (source_size < 2) { return false; }
    const uint16_t value = read_u16(source);
    rgba[0] = scale5((uint16_t)((value >> 10) & 0x1F));
    rgba[1] = scale5((uint16_t)((value >> 5) & 0x1F));
    rgba[2] = scale5((uint16_t)(value & 0x1F));
    rgba[3] = 255;
    *consumed = 2;
    return true;
  }
  if (bpp == 8) {
    if (source_size < 1) { return false; }
    if (grayscale) {
      rgba[0] = source[0];
      rgba[1] = source[0];
      rgba[2] = source[0];
      rgba[3] = 255;
    } else {
      if (source[0] >= palette_count) { return false; }
      memcpy(rgba, palette + (size_t)source[0] * 4, 4);
    }
    *consumed = 1;
    return true;
  }
  if (bpp == 15) {
    if (source_size < 2) { return false; }
    const uint16_t value = read_u16(source);
    rgba[0] = scale5((uint16_t)((value >> 10) & 0x1F));
    rgba[1] = scale5((uint16_t)((value >> 5) & 0x1F));
    rgba[2] = scale5((uint16_t)(value & 0x1F));
    rgba[3] = (value & 0x8000) != 0 ? 255 : 0;
    *consumed = 2;
    return true;
  }
  return false;
}

ImageLoadResult image_decode_tga(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }
  const uint8_t *bytes = file_result.file.bytes;
  const size_t length = file_result.file.length;

  if (length < 18) {
    result.error = bigeye_error_create("invalid TGA header");
    file_data_free(&file_result.file);
    return result;
  }

  const uint8_t id_length = bytes[0];
  const uint8_t color_map_type = bytes[1];
  const uint8_t image_type = bytes[2];
  const uint16_t color_map_length = read_u16(bytes + 5);
  uint8_t color_map_depth = bytes[7];
  const uint16_t width = read_u16(bytes + 12);
  const uint16_t height = read_u16(bytes + 14);
  const uint8_t bpp = bytes[16];
  const uint8_t descriptor = bytes[17];

  const bool rle = image_type == 9 || image_type == 10 || image_type == 11;
  const bool grayscale = image_type == 3 || image_type == 11;
  const bool color_mapped = image_type == 1 || image_type == 9;
  const bool true_color = image_type == 2 || image_type == 10;
  if (!rle && !grayscale && !color_mapped && !true_color) {
    result.error = bigeye_error_create("unsupported TGA image type");
    file_data_free(&file_result.file);
    return result;
  }
  if (width == 0 || height == 0) {
    result.error = bigeye_error_create("invalid TGA dimensions");
    file_data_free(&file_result.file);
    return result;
  }

  const size_t pixel_count = (size_t)width * (size_t)height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("TGA image too large");
    file_data_free(&file_result.file);
    return result;
  }

  size_t offset = 18 + id_length;
  if (offset > length) {
    result.error = bigeye_error_create("truncated TGA header");
    file_data_free(&file_result.file);
    return result;
  }

  uint8_t palette[256 * 4] = {};
  if (color_map_type == 1) {
    if (color_map_length > 256 ||
        (color_map_depth != 15 && color_map_depth != 16 && color_map_depth != 24 && color_map_depth != 32)) {
      result.error = bigeye_error_create("unsupported TGA palette");
      file_data_free(&file_result.file);
      return result;
    }
    const size_t palette_bpp = (color_map_depth + 7) / 8;
    if (offset + (size_t)color_map_length * palette_bpp > length) {
      result.error = bigeye_error_create("truncated TGA palette");
      file_data_free(&file_result.file);
      return result;
    }
    for (size_t i = 0; i < color_map_length; ++i) {
      size_t consumed = 0;
      if (!tga_convert_pixel(bytes + offset + i * palette_bpp, length - (offset + i * palette_bpp), &consumed, color_map_depth,
                             false, nullptr, 0, palette + i * 4)) {
        result.error = bigeye_error_create("invalid TGA palette entry");
        file_data_free(&file_result.file);
        return result;
      }
    }
    offset += (size_t)color_map_length * palette_bpp;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    file_data_free(&file_result.file);
    return result;
  }

  const bool top_origin = (descriptor & 0x20) != 0;
  const bool right_origin = (descriptor & 0x10) != 0;
  size_t pixel_index = 0;

  while (pixel_index < pixel_count) {
    if (offset >= length) {
      result.error = bigeye_error_create("truncated TGA pixel data");
      free(pixels);
      file_data_free(&file_result.file);
      return result;
    }

    size_t count = 1;
    bool repeat = false;
    if (rle) {
      const uint8_t header = bytes[offset++];
      count = (size_t)(header & 0x7F) + 1;
      repeat = (header & 0x80) != 0;
      if (pixel_index + count > pixel_count) {
        result.error = bigeye_error_create("invalid TGA RLE packet");
        free(pixels);
        file_data_free(&file_result.file);
        return result;
      }
    }

    if (repeat) {
      uint8_t rgba[4] = {};
      size_t consumed = 0;
      if (!tga_convert_pixel(bytes + offset, length - offset, &consumed, bpp, grayscale, color_map_type == 1 ? palette : nullptr,
                             color_map_type == 1 ? color_map_length : 0, rgba)) {
        result.error = bigeye_error_create("invalid TGA pixel data");
        free(pixels);
        file_data_free(&file_result.file);
        return result;
      }
      offset += consumed;
      for (size_t i = 0; i < count; ++i) {
        const size_t source_y = pixel_index / width;
        const size_t source_x = pixel_index % width;
        const size_t dest_x = right_origin ? width - 1 - source_x : source_x;
        const size_t dest_y = top_origin ? source_y : height - 1 - source_y;
        memcpy(pixels + (dest_y * width + dest_x) * 4, rgba, 4);
        pixel_index++;
      }
    } else {
      for (size_t i = 0; i < count; ++i) {
        if (offset > length) {
          result.error = bigeye_error_create("truncated TGA pixel data");
          free(pixels);
          file_data_free(&file_result.file);
          return result;
        }
        uint8_t rgba[4] = {};
        size_t consumed = 0;
        if (!tga_convert_pixel(bytes + offset, length - offset, &consumed, bpp, grayscale,
                               color_map_type == 1 ? palette : nullptr, color_map_type == 1 ? color_map_length : 0, rgba)) {
          result.error = bigeye_error_create("invalid TGA pixel data");
          free(pixels);
          file_data_free(&file_result.file);
          return result;
        }
        offset += consumed;
        const size_t source_y = pixel_index / width;
        const size_t source_x = pixel_index % width;
        const size_t dest_x = right_origin ? width - 1 - source_x : source_x;
        const size_t dest_y = top_origin ? source_y : height - 1 - source_y;
        memcpy(pixels + (dest_y * width + dest_x) * 4, rgba, 4);
        pixel_index++;
      }
    }
  }

  file_data_free(&file_result.file);
  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
