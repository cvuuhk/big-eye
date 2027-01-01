#define _POSIX_C_SOURCE 200809L

#include "navigator.h"

#include "image.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct AppendPathResult {
  bool success;
  BigEyeError *error;
} AppendPathResult;

static char *duplicate_string(const char *text) {
  const size_t length = strlen(text) + 1;
  char *copy = malloc(length);
  if (copy != nullptr) { memcpy(copy, text, length); }
  return copy;
}

static bool is_ascii_digit(unsigned char c) { return c >= '0' && c <= '9'; }

static bool is_ascii_whitespace(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

static unsigned char ascii_lower(unsigned char c) { return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c; }

static int compare_byte(unsigned char a, unsigned char b) { return a < b ? -1 : (a > b ? 1 : 0); }

static int compare_left(const unsigned char *left, size_t left_len, const unsigned char *right, size_t right_len,
                        size_t *left_index, size_t *right_index) {
  for (;;) {
    const bool left_digit = *left_index < left_len && is_ascii_digit(left[*left_index]);
    const bool right_digit = *right_index < right_len && is_ascii_digit(right[*right_index]);

    if (left_digit && right_digit) {
      const int order = compare_byte(left[*left_index], right[*right_index]);
      if (order != 0) { return order; }
    } else if (left_digit) {
      return 1;
    } else if (right_digit) {
      return -1;
    } else {
      return 0;
    }

    (*left_index)++;
    (*right_index)++;
  }
}

static int compare_right(const unsigned char *left, size_t left_len, const unsigned char *right, size_t right_len,
                         size_t *left_index, size_t *right_index) {
  int bias = 0;
  for (;;) {
    const bool left_digit = *left_index < left_len && is_ascii_digit(left[*left_index]);
    const bool right_digit = *right_index < right_len && is_ascii_digit(right[*right_index]);

    if (left_digit && right_digit) {
      if (bias == 0) { bias = compare_byte(left[*left_index], right[*right_index]); }
    } else if (left_digit) {
      return 1;
    } else if (right_digit) {
      return -1;
    } else {
      return bias;
    }

    (*left_index)++;
    (*right_index)++;
  }
}

static int natsort(const char *left_text, const char *right_text, bool insensitive) {
  const unsigned char *left = (const unsigned char *)left_text;
  const unsigned char *right = (const unsigned char *)right_text;
  const size_t left_len = strlen(left_text);
  const size_t right_len = strlen(right_text);
  size_t left_index = 0;
  size_t right_index = 0;

  for (;;) {
    while (left_index < left_len && is_ascii_whitespace(left[left_index])) { left_index++; }
    while (right_index < right_len && is_ascii_whitespace(right[right_index])) { right_index++; }

    const bool left_present = left_index < left_len;
    const bool right_present = right_index < right_len;
    if (left_present && right_present) {
      unsigned char left_char = left[left_index];
      unsigned char right_char = right[right_index];

      if (is_ascii_digit(left_char) && is_ascii_digit(right_char)) {
        const int order = (left_char == '0' || right_char == '0')
                              ? compare_left(left, left_len, right, right_len, &left_index, &right_index)
                              : compare_right(left, left_len, right, right_len, &left_index, &right_index);
        if (order != 0) { return order; }
        continue;
      }

      if (insensitive) {
        left_char = ascii_lower(left_char);
        right_char = ascii_lower(right_char);
      }
      const int order = compare_byte(left_char, right_char);
      if (order != 0) { return order; }
      left_index++;
      right_index++;
    } else if (left_present) {
      return 1;
    } else if (right_present) {
      return -1;
    } else {
      return 0;
    }
  }
}

static int natural_compare(const char *a, const char *b) {
  const int order = natsort(a, b, true);
  if (order != 0) { return order; }
  return strcmp(a, b);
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
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) { continue; }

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
    if (!image_format_from_path(full_path, nullptr)) {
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
