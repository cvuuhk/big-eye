#include "decoders.h"
#include "file_data.h"

#include <jxl/decode.h>
#include <stdlib.h>

ImageLoadResult image_decode_jpeg_xl(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }

  JxlDecoder *decoder = JxlDecoderCreate(nullptr);
  if (decoder == nullptr) {
    result.error = bigeye_error_create("failed to create JPEG XL decoder");
    file_data_free(&file_result.file);
    return result;
  }

  if (JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS) {
    result.error = bigeye_error_create("failed to configure JPEG XL decoder");
    JxlDecoderDestroy(decoder);
    file_data_free(&file_result.file);
    return result;
  }

  if (JxlDecoderSetInput(decoder, file_result.file.bytes, file_result.file.length) != JXL_DEC_SUCCESS) {
    result.error = bigeye_error_create("failed to set JPEG XL input");
    JxlDecoderDestroy(decoder);
    file_data_free(&file_result.file);
    return result;
  }
  JxlDecoderCloseInput(decoder);

  const JxlPixelFormat pixel_format = {
      .num_channels = 4,
      .data_type = JXL_TYPE_UINT8,
      .endianness = JXL_NATIVE_ENDIAN,
      .align = 0,
  };

  uint8_t *pixels = nullptr;
  int width = 0;
  int height = 0;
  bool finished = false;
  BigEyeError *error = nullptr;

  while (!finished && error == nullptr) {
    const JxlDecoderStatus status = JxlDecoderProcessInput(decoder);
    switch (status) {
    case JXL_DEC_BASIC_INFO: {
      JxlBasicInfo info = {};
      if (JxlDecoderGetBasicInfo(decoder, &info) != JXL_DEC_SUCCESS || info.xsize == 0 || info.ysize == 0 || info.xsize > 65536 ||
          info.ysize > 65536) {
        error = bigeye_error_create("invalid JPEG XL dimensions");
      } else {
        width = (int)info.xsize;
        height = (int)info.ysize;
      }
      break;
    }
    case JXL_DEC_NEED_IMAGE_OUT_BUFFER: {
      size_t buffer_size = 0;
      if (pixels != nullptr) {
        error = bigeye_error_create("unexpected JPEG XL output buffer request");
        break;
      }
      if (JxlDecoderImageOutBufferSize(decoder, &pixel_format, &buffer_size) != JXL_DEC_SUCCESS) {
        error = bigeye_error_create("failed to get JPEG XL output size");
        break;
      }
      pixels = malloc(buffer_size);
      if (pixels == nullptr) {
        error = bigeye_error_create("out of memory");
        break;
      }
      if (JxlDecoderSetImageOutBuffer(decoder, &pixel_format, pixels, buffer_size) != JXL_DEC_SUCCESS) {
        error = bigeye_error_create("failed to set JPEG XL output buffer");
      }
      break;
    }
    case JXL_DEC_FULL_IMAGE: finished = true; break;
    case JXL_DEC_SUCCESS: finished = true; break;
    case JXL_DEC_ERROR:
    case JXL_DEC_NEED_MORE_INPUT:
    case JXL_DEC_NEED_PREVIEW_OUT_BUFFER:
    case JXL_DEC_JPEG_NEED_MORE_OUTPUT:
    case JXL_DEC_BOX_NEED_MORE_OUTPUT:
    default: error = bigeye_error_create("failed to decode JPEG XL image"); break;
    }
  }

  JxlDecoderDestroy(decoder);
  file_data_free(&file_result.file);

  if (error != nullptr || !finished || pixels == nullptr || width <= 0 || height <= 0) {
    free(pixels);
    result.error = error != nullptr ? error : bigeye_error_create("failed to decode JPEG XL image");
    return result;
  }

  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
