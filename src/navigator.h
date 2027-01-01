#pragma once

#include "bigeye_error.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct Navigator {
  char **paths;
  size_t count;
  size_t capacity;
  size_t index;
} Navigator;

typedef struct NavigatorInitResult {
  bool success;
  union {
    Navigator navigator;
    BigEyeError *error;
  };
} NavigatorInitResult;

NavigatorInitResult navigator_init(const char *path);
void navigator_free(Navigator *navigator);
const char *navigator_current(const Navigator *navigator);
const char *navigator_peek(const Navigator *navigator, int offset);
const char *navigator_next(Navigator *navigator);
const char *navigator_prev(Navigator *navigator);
