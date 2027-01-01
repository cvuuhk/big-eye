#include "decoders.h"
#include "file_data.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_u16(const uint8_t *data) { return (uint16_t)(data[0] | ((uint16_t)data[1] << 8)); }

static uint32_t read_u32(const uint8_t *data) {
  return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static uint8_t mask_channel(uint32_t value, uint32_t mask) {
  if (mask == 0) { return 0; }
  unsigned shift = 0;
  while ((mask & 1u) == 0) {
    mask >>= 1;
    shift++;
  }
  const uint32_t max_value = mask;
  unsigned bits = 0;
  while (mask != 0) {
    bits++;
    mask >>= 1;
  }
  uint32_t component = (value >> shift) & max_value;
  if (bits > 8) { component >>= bits - 8; }
  if (bits < 8) { component = (component * 255u) / max_value; }
  return (uint8_t)component;
}

static bool write_palette_pixel(uint8_t *pixels, size_t width, size_t height, size_t x, size_t y, uint32_t index,
                                const uint8_t *palette, uint32_t palette_count) {
  if (index >= palette_count || x >= width || y >= height) { return false; }
  const uint8_t *entry = palette + (size_t)index * 4;
  const size_t offset = (y * width + x) * 4;
  pixels[offset + 0] = entry[2];
  pixels[offset + 1] = entry[1];
  pixels[offset + 2] = entry[0];
  pixels[offset + 3] = 255;
  return true;
}

static bool decode_bmp_rle(const uint8_t *bytes, size_t length, size_t pixel_offset, size_t width, size_t height, bool top_down,
                           bool rle4, const uint8_t *palette, uint32_t palette_count, uint8_t *pixels) {
  size_t cursor = pixel_offset;
  size_t x = 0;
  size_t y = 0;
  bool done = false;

  while (!done && y < height) {
    if (cursor + 2 > length) { return false; }
    const uint8_t first = bytes[cursor++];
    const uint8_t second = bytes[cursor++];

    if (first > 0) {
      for (uint8_t i = 0; i < first && x < width; ++i) {
        uint32_t index = second;
        if (rle4) { index = (i % 2 == 0) ? (second >> 4) : (second & 0x0F); }
        const size_t dest_y = top_down ? y : height - 1 - y;
        if (!write_palette_pixel(pixels, width, height, x, dest_y, index, palette, palette_count)) { return false; }
        x++;
      }
      continue;
    }

    if (second == 0) {
      x = 0;
      y++;
      continue;
    }
    if (second == 1) {
      done = true;
      continue;
    }
    if (second == 2) {
      if (cursor + 2 > length) { return false; }
      x += bytes[cursor++];
      y += bytes[cursor++];
      if (x > width || y > height) { return false; }
      continue;
    }

    const size_t count = second;
    const size_t bytes_used = rle4 ? (count + 1) / 2 : count;
    if (cursor + bytes_used > length) { return false; }
    for (size_t i = 0; i < count && x < width; ++i) {
      uint32_t index = 0;
      if (rle4) {
        const uint8_t byte = bytes[cursor + i / 2];
        index = (i % 2 == 0) ? (byte >> 4) : (byte & 0x0F);
      } else {
        index = bytes[cursor + i];
      }
      const size_t dest_y = top_down ? y : height - 1 - y;
      if (!write_palette_pixel(pixels, width, height, x, dest_y, index, palette, palette_count)) { return false; }
      x++;
    }
    cursor += bytes_used;
    if ((bytes_used & 1u) != 0) { cursor++; }
  }

  return true;
}

ImageLoadResult image_decode_bmp(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }
  const uint8_t *bytes = file_result.file.bytes;
  const size_t length = file_result.file.length;

  if (length < 54 || bytes[0] != 'B' || bytes[1] != 'M') {
    result.error = bigeye_error_create("invalid BMP header");
    file_data_free(&file_result.file);
    return result;
  }

  const uint32_t pixel_offset = read_u32(bytes + 10);
  const uint32_t dib_size = read_u32(bytes + 14);
  if (dib_size < 40 || 14 + (size_t)dib_size > length) {
    result.error = bigeye_error_create("unsupported BMP header");
    file_data_free(&file_result.file);
    return result;
  }

  const int32_t width_raw = (int32_t)read_u32(bytes + 18);
  const int32_t height_raw = (int32_t)read_u32(bytes + 22);
  const uint16_t planes = read_u16(bytes + 26);
  const uint16_t bpp = read_u16(bytes + 28);
  const uint32_t compression = read_u32(bytes + 30);
  const uint32_t colors_used = read_u32(bytes + 46);

  if (width_raw <= 0 || height_raw == 0 || planes != 1) {
    result.error = bigeye_error_create("invalid BMP dimensions");
    file_data_free(&file_result.file);
    return result;
  }

  const bool bitfields = compression == 3;
  const bool rle8 = compression == 1;
  const bool rle4 = compression == 2;
  if (compression != 0 && !bitfields && !rle8 && !rle4) {
    result.error = bigeye_error_create("unsupported BMP compression");
    file_data_free(&file_result.file);
    return result;
  }
  if ((rle8 && bpp != 8) || (rle4 && bpp != 4) || (bitfields && (bpp != 16 && bpp != 32))) {
    result.error = bigeye_error_create("unsupported BMP pixel format");
    file_data_free(&file_result.file);
    return result;
  }
  if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) {
    result.error = bigeye_error_create("unsupported BMP pixel format");
    file_data_free(&file_result.file);
    return result;
  }
  if (bpp <= 8 && bitfields) {
    result.error = bigeye_error_create("unsupported BMP compression");
    file_data_free(&file_result.file);
    return result;
  }

  const bool top_down = height_raw < 0;
  const size_t width = (size_t)width_raw;
  const size_t height = top_down ? (size_t)(-(int64_t)height_raw) : (size_t)height_raw;
  if (width > 65536 || height > 65536 || height > SIZE_MAX / width) {
    result.error = bigeye_error_create("BMP image too large");
    file_data_free(&file_result.file);
    return result;
  }
  const size_t pixel_count = width * height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("BMP image too large");
    file_data_free(&file_result.file);
    return result;
  }

  uint32_t red_mask = 0;
  uint32_t green_mask = 0;
  uint32_t blue_mask = 0;
  uint32_t alpha_mask = 0;
  if (bpp == 16) {
    red_mask = 0x7C00;
    green_mask = 0x03E0;
    blue_mask = 0x001F;
  }
  if (bitfields) {
    if (length < 66) {
      result.error = bigeye_error_create("invalid BMP bitfield masks");
      file_data_free(&file_result.file);
      return result;
    }
    red_mask = read_u32(bytes + 54);
    green_mask = read_u32(bytes + 58);
    blue_mask = read_u32(bytes + 62);
    if (dib_size >= 56 && length >= 70) { alpha_mask = read_u32(bytes + 66); }
  }

  size_t color_table_offset = 14 + (size_t)dib_size;
  if (bitfields && dib_size == 40) { color_table_offset += 12; }
  uint32_t palette_count = 0;
  if (bpp <= 8) {
    palette_count = colors_used != 0 ? colors_used : (1u << bpp);
    if (palette_count > 256 || color_table_offset + (size_t)palette_count * 4 > length) {
      result.error = bigeye_error_create("invalid BMP palette");
      file_data_free(&file_result.file);
      return result;
    }
  }
  const uint8_t *palette = bytes + color_table_offset;

  const size_t row_stride = (((size_t)width * bpp + 31) / 32) * 4;
  if (!rle8 && !rle4) {
    if (pixel_offset > length || row_stride > (length - pixel_offset) / height) {
      result.error = bigeye_error_create("truncated BMP pixel data");
      file_data_free(&file_result.file);
      return result;
    }
  } else if (pixel_offset >= length) {
    result.error = bigeye_error_create("truncated BMP pixel data");
    file_data_free(&file_result.file);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    file_data_free(&file_result.file);
    return result;
  }

  if (rle8 || rle4) {
    if (palette_count > 0) {
      const uint8_t *background = palette;
      for (size_t i = 0; i < pixel_count; ++i) {
        pixels[i * 4 + 0] = background[2];
        pixels[i * 4 + 1] = background[1];
        pixels[i * 4 + 2] = background[0];
        pixels[i * 4 + 3] = 255;
      }
    } else {
      memset(pixels, 0, pixel_count * 4);
    }
    if (!decode_bmp_rle(bytes, length, pixel_offset, width, height, top_down, rle4, palette, palette_count, pixels)) {
      free(pixels);
      result.error = bigeye_error_create("invalid BMP RLE data");
      file_data_free(&file_result.file);
      return result;
    }
  } else {
    for (size_t y = 0; y < height; ++y) {
      const size_t source_y = top_down ? y : height - 1 - y;
      const uint8_t *row = bytes + pixel_offset + source_y * row_stride;
      for (size_t x = 0; x < width; ++x) {
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 255;

        if (bpp == 24) {
          const uint8_t *pixel = row + x * 3;
          b = pixel[0];
          g = pixel[1];
          r = pixel[2];
        } else if (bpp == 32) {
          const uint32_t value = read_u32(row + x * 4);
          if (bitfields) {
            r = mask_channel(value, red_mask);
            g = mask_channel(value, green_mask);
            b = mask_channel(value, blue_mask);
            a = alpha_mask != 0 ? mask_channel(value, alpha_mask) : 255;
          } else {
            b = row[x * 4 + 0];
            g = row[x * 4 + 1];
            r = row[x * 4 + 2];
          }
        } else if (bpp == 16) {
          const uint32_t value = read_u16(row + x * 2);
          r = mask_channel(value, red_mask);
          g = mask_channel(value, green_mask);
          b = mask_channel(value, blue_mask);
          a = alpha_mask != 0 ? mask_channel(value, alpha_mask) : 255;
        } else {
          uint32_t index = 0;
          if (bpp == 8) {
            index = row[x];
          } else if (bpp == 4) {
            const uint8_t byte = row[x / 2];
            index = (x % 2 == 0) ? (byte >> 4) : (byte & 0x0F);
          } else {
            index = (row[x / 8] >> (7 - (x % 8))) & 1u;
          }
          if (index >= palette_count) {
            free(pixels);
            result.error = bigeye_error_create("invalid BMP palette index");
            file_data_free(&file_result.file);
            return result;
          }
          const uint8_t *entry = palette + index * 4;
          b = entry[0];
          g = entry[1];
          r = entry[2];
        }

        const size_t offset = (y * width + x) * 4;
        pixels[offset + 0] = r;
        pixels[offset + 1] = g;
        pixels[offset + 2] = b;
        pixels[offset + 3] = a;
      }
    }
  }

  file_data_free(&file_result.file);
  result.success = true;
  result.image.width = (int)width;
  result.image.height = (int)height;
  result.image.pixels = pixels;
  return result;
}
