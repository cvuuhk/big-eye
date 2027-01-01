#include "decoders.h"

#include <openjpeg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Jp2Error {
  char message[256];
} Jp2Error;

static void jp2_error_callback(const char *message, void *data) {
  Jp2Error *error = data;
  if (error == nullptr || message == nullptr) { return; }
  snprintf(error->message, sizeof(error->message), "%s", message);
}

static uint8_t clamp_u8(int value) {
  if (value < 0) { return 0; }
  if (value > 255) { return 255; }
  return (uint8_t)value;
}

static uint8_t jp2_sample(const opj_image_comp_t *component, uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
  if (component == nullptr || component->data == nullptr || component->w == 0 || component->h == 0 || component->prec == 0 ||
      component->prec > 31) {
    return 0;
  }
  uint32_t sample_x = (uint32_t)(((uint64_t)x * component->w) / width);
  uint32_t sample_y = (uint32_t)(((uint64_t)y * component->h) / height);
  if (sample_x >= component->w) { sample_x = component->w - 1; }
  if (sample_y >= component->h) { sample_y = component->h - 1; }

  int32_t value = component->data[(size_t)sample_y * component->w + sample_x];
  if (component->sgnd) { value += (int32_t)(1u << (component->prec - 1)); }
  if (component->prec > 8) {
    value >>= component->prec - 8;
  } else if (component->prec < 8) {
    value = (value * 255) / ((1 << component->prec) - 1);
  }
  return clamp_u8(value);
}

static OPJ_CODEC_FORMAT detect_jp2_codec(const char *path) {
  uint8_t signature[12] = {};
  FILE *file = fopen(path, "rb");
  if (file == nullptr) { return OPJ_CODEC_UNKNOWN; }
  const size_t read = fread(signature, 1, sizeof(signature), file);
  fclose(file);

  if (read >= 12 && signature[4] == 'j' && signature[5] == 'P' && signature[6] == ' ' && signature[7] == ' ' &&
      signature[8] == '\r' && signature[9] == '\n' && signature[10] == 0x87 && signature[11] == '\n') {
    return OPJ_CODEC_JP2;
  }
  if (read >= 4 && signature[0] == 0xFF && signature[1] == 0x4F && signature[2] == 0xFF && signature[3] == 0x51) {
    return OPJ_CODEC_J2K;
  }
  if (read >= 4 && signature[0] == '\r' && signature[1] == '\n' && signature[2] == 0x87 && signature[3] == '\n') {
    return OPJ_CODEC_JP2;
  }
  return OPJ_CODEC_UNKNOWN;
}

ImageLoadResult image_decode_jpeg_2000(const char *path) {
  ImageLoadResult result = {};
  const OPJ_CODEC_FORMAT codec_format = detect_jp2_codec(path);
  if (codec_format == OPJ_CODEC_UNKNOWN) {
    result.error = bigeye_error_create("invalid JPEG 2000 signature");
    return result;
  }

  opj_dparameters_t parameters = {};
  opj_set_default_decoder_parameters(&parameters);

  opj_codec_t *codec = opj_create_decompress(codec_format);
  if (codec == nullptr) {
    result.error = bigeye_error_create("failed to create JPEG 2000 decoder");
    return result;
  }

  Jp2Error jp2_error = {};
  opj_set_info_handler(codec, nullptr, nullptr);
  opj_set_warning_handler(codec, nullptr, nullptr);
  opj_set_error_handler(codec, jp2_error_callback, &jp2_error);

  if (!opj_setup_decoder(codec, &parameters)) {
    result.error = bigeye_error_create("failed to configure JPEG 2000 decoder");
    opj_destroy_codec(codec);
    return result;
  }

  opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
  if (stream == nullptr) {
    result.error = bigeye_error_create("failed to open JPEG 2000 file");
    opj_destroy_codec(codec);
    return result;
  }

  opj_image_t *opj_image = nullptr;
  if (!opj_read_header(stream, codec, &opj_image) || opj_image == nullptr) {
    result.error = bigeye_error_create(jp2_error.message[0] != '\0' ? jp2_error.message : "failed to read JPEG 2000 header");
    if (opj_image != nullptr) { opj_image_destroy(opj_image); }
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    return result;
  }

  if (!opj_set_decode_area(codec, opj_image, opj_image->x0, opj_image->y0, opj_image->x1, opj_image->y1) ||
      !opj_decode(codec, stream, opj_image) || !opj_end_decompress(codec, stream)) {
    result.error = bigeye_error_create(jp2_error.message[0] != '\0' ? jp2_error.message : "failed to decode JPEG 2000 image");
    opj_image_destroy(opj_image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    return result;
  }

  if (opj_image->numcomps == 0 || opj_image->comps == nullptr || opj_image->comps[0].w == 0 || opj_image->comps[0].h == 0) {
    result.error = bigeye_error_create("invalid JPEG 2000 image data");
    opj_image_destroy(opj_image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    return result;
  }

  const uint32_t width = opj_image->comps[0].w;
  const uint32_t height = opj_image->comps[0].h;
  if (width > 65536 || height > 65536 || (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    result.error = bigeye_error_create("JPEG 2000 image too large");
    opj_image_destroy(opj_image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    return result;
  }

  const size_t pixel_count = (size_t)width * (size_t)height;
  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    opj_image_destroy(opj_image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    return result;
  }

  const bool is_sycc = opj_image->color_space == OPJ_CLRSPC_SYCC;
  const bool has_alpha = opj_image->numcomps >= 4;
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      uint8_t r = 0;
      uint8_t g = 0;
      uint8_t b = 0;
      uint8_t a = 255;
      if (opj_image->numcomps < 3) {
        r = g = b = jp2_sample(&opj_image->comps[0], x, y, width, height);
        if (opj_image->numcomps >= 2) { a = jp2_sample(&opj_image->comps[1], x, y, width, height); }
      } else {
        const uint8_t c0 = jp2_sample(&opj_image->comps[0], x, y, width, height);
        const uint8_t c1 = jp2_sample(&opj_image->comps[1], x, y, width, height);
        const uint8_t c2 = jp2_sample(&opj_image->comps[2], x, y, width, height);
        if (is_sycc) {
          const int y_value = c0;
          const int cb = (int)c1 - 128;
          const int cr = (int)c2 - 128;
          r = clamp_u8(y_value + (int)(1.402 * cr));
          g = clamp_u8(y_value - (int)(0.344136 * cb) - (int)(0.714136 * cr));
          b = clamp_u8(y_value + (int)(1.772 * cb));
        } else {
          r = c0;
          g = c1;
          b = c2;
        }
        if (has_alpha) { a = jp2_sample(&opj_image->comps[3], x, y, width, height); }
      }
      const size_t offset = ((size_t)y * width + x) * 4;
      pixels[offset + 0] = r;
      pixels[offset + 1] = g;
      pixels[offset + 2] = b;
      pixels[offset + 3] = a;
    }
  }

  opj_image_destroy(opj_image);
  opj_stream_destroy(stream);
  opj_destroy_codec(codec);

  result.success = true;
  result.image.width = (int)width;
  result.image.height = (int)height;
  result.image.pixels = pixels;
  return result;
}
