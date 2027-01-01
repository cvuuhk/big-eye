#pragma once

typedef struct BigEyeError {
  char *message;
} BigEyeError;

BigEyeError *bigeye_error_create(const char *message);
void bigeye_error_free(BigEyeError *error);
