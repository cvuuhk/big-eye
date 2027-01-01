#include "file_data.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BigEyeError *file_error(const char *action, const char *path) {
  char message[512];
  snprintf(message, sizeof(message), "%s '%s': %s", action, path, strerror(errno));
  return bigeye_error_create(message);
}

FileDataResult read_file_data(const char *path) {
  FileDataResult result = {};

  FILE *file = fopen(path, "rb");
  if (file == nullptr) {
    result.error = file_error("failed to open", path);
    return result;
  }

  if (fseek(file, 0, SEEK_END) != 0) {
    result.error = file_error("failed to seek", path);
    fclose(file);
    return result;
  }

  const long size = ftell(file);
  if (size < 0) {
    result.error = file_error("failed to get size of", path);
    fclose(file);
    return result;
  }
  if (fseek(file, 0, SEEK_SET) != 0) {
    result.error = file_error("failed to seek", path);
    fclose(file);
    return result;
  }

  const size_t length = (size_t)size;
  uint8_t *bytes = malloc(length > 0 ? length : 1);
  if (bytes == nullptr) {
    result.error = bigeye_error_create("out of memory");
    fclose(file);
    return result;
  }

  if (length > 0 && fread(bytes, 1, length, file) != length) {
    result.error = file_error("failed to read", path);
    free(bytes);
    fclose(file);
    return result;
  }

  fclose(file);
  result.success = true;
  result.file.bytes = bytes;
  result.file.length = length;
  return result;
}

void file_data_free(FileData *file) {
  free(file->bytes);
  *file = (FileData){};
}
