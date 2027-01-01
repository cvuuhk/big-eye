#pragma once

#include "image.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct Prefetcher Prefetcher;

typedef enum PrefetchResult {
  PREFETCH_NOT_FOUND,
  PREFETCH_READY,
  PREFETCH_FAILED,
} PrefetchResult;

bool prefetcher_create(Prefetcher **prefetcher);
void prefetcher_destroy(Prefetcher *prefetcher);
void prefetcher_request(Prefetcher *prefetcher, size_t slot, const char *path);
PrefetchResult prefetcher_take(Prefetcher *prefetcher, const char *path, Image *image);
