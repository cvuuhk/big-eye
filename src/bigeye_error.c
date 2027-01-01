#include "bigeye_error.h"

#include <stdlib.h>
#include <string.h>

static char fallback_message[] = "unknown error";
static BigEyeError fallback_error = {.message = fallback_message};

BigEyeError *bigeye_error_create(const char *message) {
  if (message == nullptr) { message = fallback_message; }

  const size_t length = strlen(message);
  char *copy = malloc(length + 1);
  if (copy == nullptr) { return &fallback_error; }

  BigEyeError *error = malloc(sizeof(*error));
  if (error == nullptr) {
    free(copy);
    return &fallback_error;
  }

  memcpy(copy, message, length + 1);
  error->message = copy;
  return error;
}

void bigeye_error_free(BigEyeError *error) {
  if (error == nullptr || error == &fallback_error) { return; }
  free(error->message);
  free(error);
}
