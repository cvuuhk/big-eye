#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct Navigator {
  char **paths;
  size_t count;
  size_t capacity;
  size_t index;
} Navigator;

bool navigator_init(Navigator *navigator, const char *path, char *error, size_t error_size);
void navigator_free(Navigator *navigator);
const char *navigator_current(const Navigator *navigator);
const char *navigator_peek(const Navigator *navigator, int offset);
const char *navigator_next(Navigator *navigator);
const char *navigator_prev(Navigator *navigator);
