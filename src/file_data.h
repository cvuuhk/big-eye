#pragma once

#include "bigeye_error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct FileData {
  uint8_t *bytes;
  size_t length;
} FileData;

typedef struct FileDataResult {
  bool success;
  union {
    FileData file;
    BigEyeError *error;
  };
} FileDataResult;

FileDataResult read_file_data(const char *path);
void file_data_free(FileData *file);
