#define _POSIX_C_SOURCE 200809L

#include "navigator.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct AppendPathResult {
  bool success;
  union {
    Navigator *navigator;
    BigEyeError *error;
  };
} AppendPathResult;

static char *duplicate_string(const char *text) {
  const size_t length = strlen(text) + 1;
  char *copy = malloc(length);
  if (copy != nullptr) { memcpy(copy, text, length); }
  return copy;
}

static bool ends_with_png(const char *name) {
  const size_t length = strlen(name);
  if (length < 4) { return false; }
  const char *ext = name + length - 4;
  return ext[0] == '.' && (ext[1] == 'p' || ext[1] == 'P') && (ext[2] == 'n' || ext[2] == 'N') &&
         (ext[3] == 'g' || ext[3] == 'G');
}

static int natural_compare(const char *a, const char *b) {
  while (*a != '\0' && *b != '\0') {
    if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
      const char *a_start = a;
      const char *b_start = b;
      while (*a == '0') { a++; }
      while (*b == '0') { b++; }

      const char *a_digits = a;
      const char *b_digits = b;
      while (isdigit((unsigned char)*a)) { a++; }
      while (isdigit((unsigned char)*b)) { b++; }

      const size_t a_length = (size_t)(a - a_digits);
      const size_t b_length = (size_t)(b - b_digits);
      if (a_length != b_length) { return a_length < b_length ? -1 : 1; }

      const int digit_cmp = memcmp(a_digits, b_digits, a_length);
      if (digit_cmp != 0) { return digit_cmp < 0 ? -1 : 1; }

      const size_t a_total = (size_t)(a - a_start);
      const size_t b_total = (size_t)(b - b_start);
      if (a_total != b_total) { return a_total < b_total ? -1 : 1; }
      continue;
    }

    const unsigned char a_char = (unsigned char)*a;
    const unsigned char b_char = (unsigned char)*b;
    if (a_char != b_char) { return a_char < b_char ? -1 : 1; }
    a++;
    b++;
  }

  if (*a == '\0' && *b == '\0') { return 0; }
  return *a == '\0' ? -1 : 1;
}

static int compare_paths(const void *lhs, const void *rhs) {
  const char *const *a = lhs;
  const char *const *b = rhs;
  return natural_compare(*a, *b);
}

static char *directory_prefix(const char *path) {
  const char *slash = strrchr(path, '/');
  if (slash == nullptr) { return duplicate_string(""); }
  const size_t length = (size_t)(slash - path + 1);
  char *prefix = malloc(length + 1);
  if (prefix != nullptr) {
    memcpy(prefix, path, length);
    prefix[length] = '\0';
  }
  return prefix;
}

static AppendPathResult append_path(Navigator *navigator, const char *path) {
  AppendPathResult result = {};

  if (navigator->count == navigator->capacity) {
    const size_t new_capacity = navigator->capacity == 0 ? 16 : navigator->capacity * 2;
    char **new_paths = realloc(navigator->paths, new_capacity * sizeof(char *));
    if (new_paths == nullptr) {
      result.error = bigeye_error_create("out of memory");
      return result;
    }
    navigator->paths = new_paths;
    navigator->capacity = new_capacity;
  }

  char *copy = duplicate_string(path);
  if (copy == nullptr) {
    result.error = bigeye_error_create("out of memory");
    return result;
  }
  navigator->paths[navigator->count++] = copy;
  result.success = true;
  result.navigator = navigator;
  return result;
}

NavigatorInitResult navigator_init(const char *path) {
  NavigatorInitResult result = {};
  Navigator navigator = {};

  char *prefix = directory_prefix(path);
  if (prefix == nullptr) {
    result.error = bigeye_error_create("out of memory");
    return result;
  }

  const char *directory = prefix[0] == '\0' ? "." : prefix;
  DIR *dir = opendir(directory);
  if (dir == nullptr) {
    free(prefix);
    result.error = bigeye_error_create("failed to open directory");
    return result;
  }

  struct dirent *entry;
  while ((entry = readdir(dir)) != nullptr) {
    if (!ends_with_png(entry->d_name)) { continue; }

    const size_t prefix_length = strlen(prefix);
    const size_t name_length = strlen(entry->d_name);
    char *full_path = malloc(prefix_length + name_length + 1);
    if (full_path == nullptr) {
      closedir(dir);
      free(prefix);
      navigator_free(&navigator);
      result.error = bigeye_error_create("out of memory");
      return result;
    }
    memcpy(full_path, prefix, prefix_length);
    memcpy(full_path + prefix_length, entry->d_name, name_length + 1);

    struct stat info = {};
    if (stat(full_path, &info) != 0 || !S_ISREG(info.st_mode)) {
      free(full_path);
      continue;
    }

    AppendPathResult appended = append_path(&navigator, full_path);
    free(full_path);
    if (!appended.success) {
      closedir(dir);
      free(prefix);
      navigator_free(&navigator);
      result.error = appended.error;
      return result;
    }
  }
  closedir(dir);
  free(prefix);

  qsort(navigator.paths, navigator.count, sizeof(char *), compare_paths);
  for (size_t i = 0; i < navigator.count; ++i) {
    if (strcmp(navigator.paths[i], path) == 0) {
      navigator.index = i;
      result.success = true;
      result.navigator = navigator;
      return result;
    }
  }

  AppendPathResult appended = append_path(&navigator, path);
  if (!appended.success) {
    navigator_free(&navigator);
    result.error = appended.error;
    return result;
  }
  qsort(navigator.paths, navigator.count, sizeof(char *), compare_paths);
  for (size_t i = 0; i < navigator.count; ++i) {
    if (strcmp(navigator.paths[i], path) == 0) {
      navigator.index = i;
      result.success = true;
      result.navigator = navigator;
      return result;
    }
  }

  navigator_free(&navigator);
  result.error = bigeye_error_create("failed to locate image in directory");
  return result;
}

void navigator_free(Navigator *navigator) {
  for (size_t i = 0; i < navigator->count; ++i) { free(navigator->paths[i]); }
  free(navigator->paths);
  *navigator = (Navigator){};
}

const char *navigator_current(const Navigator *navigator) {
  if (navigator->count == 0) { return nullptr; }
  return navigator->paths[navigator->index];
}

const char *navigator_peek(const Navigator *navigator, int offset) {
  if (navigator->count == 0) { return nullptr; }
  long long index = (long long)navigator->index + offset;
  index %= (long long)navigator->count;
  if (index < 0) { index += (long long)navigator->count; }
  return navigator->paths[(size_t)index];
}

const char *navigator_next(Navigator *navigator) {
  if (navigator->count == 0) { return nullptr; }
  navigator->index = (navigator->index + 1) % navigator->count;
  return navigator->paths[navigator->index];
}

const char *navigator_prev(Navigator *navigator) {
  if (navigator->count == 0) { return nullptr; }
  navigator->index = (navigator->index + navigator->count - 1) % navigator->count;
  return navigator->paths[navigator->index];
}
