#include "decoders.h"
#include "file_data.h"

#include <stdlib.h>
#include <turbojpeg.h>

ImageLoadResult image_decode_jpeg(const char *path) {
  ImageLoadResult result = {};
  FileDataResult file_result = read_file_data(path);
  if (!file_result.success) {
    result.error = file_result.error;
    return result;
  }

  tjhandle handle = tjInitDecompress();
  if (handle == nullptr) {
    file_data_free(&file_result.file);
    result.error = bigeye_error_create("failed to initialize JPEG decoder");
    return result;
  }

  int width = 0;
  int height = 0;
  int subsampling = 0;
  int colorspace = 0;
  if (tjDecompressHeader3(handle, file_result.file.bytes, (unsigned long)file_result.file.length, &width, &height, &subsampling,
                          &colorspace) != 0) {
    result.error = bigeye_error_create(tjGetErrorStr2(handle));
    tjDestroy(handle);
    file_data_free(&file_result.file);
    return result;
  }
  if (width <= 0 || height <= 0) {
    result.error = bigeye_error_create("invalid JPEG dimensions");
    tjDestroy(handle);
    file_data_free(&file_result.file);
    return result;
  }

  const size_t pixel_count = (size_t)width * (size_t)height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("JPEG image too large");
    tjDestroy(handle);
    file_data_free(&file_result.file);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    tjDestroy(handle);
    file_data_free(&file_result.file);
    return result;
  }

  if (tjDecompress2(handle, file_result.file.bytes, (unsigned long)file_result.file.length, pixels, width, 0, height, TJPF_RGBA,
                    TJFLAG_FASTDCT) != 0) {
    result.error = bigeye_error_create(tjGetErrorStr2(handle));
    free(pixels);
    tjDestroy(handle);
    file_data_free(&file_result.file);
    return result;
  }

  tjDestroy(handle);
  file_data_free(&file_result.file);
  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
