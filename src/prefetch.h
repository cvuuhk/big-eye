#pragma once

#include "bigeye_error.h"
#include "image.h"

#include <stdbool.h>
#include <stddef.h>

static constexpr size_t PREFETCH_PREV_COUNT = 1;
static constexpr size_t PREFETCH_NEXT_COUNT = 5;
static constexpr size_t PREFETCH_SLOT_COUNT = PREFETCH_PREV_COUNT + PREFETCH_NEXT_COUNT;

typedef struct Prefetcher Prefetcher;

typedef struct PrefetcherCreateResult {
  bool success;
  union {
    Prefetcher *prefetcher;
    BigEyeError *error;
  };
} PrefetcherCreateResult;

typedef struct PrefetcherRequestResult {
  bool success;
  BigEyeError *error;
} PrefetcherRequestResult;

typedef struct PrefetcherTakeResult {
  bool success;
  union {
    Image image;
    BigEyeError *error;
  };
} PrefetcherTakeResult;

PrefetcherCreateResult prefetcher_create(void);
void prefetcher_destroy(Prefetcher *prefetcher);
PrefetcherRequestResult prefetcher_request(Prefetcher *prefetcher, size_t slot, const char *path);
PrefetcherTakeResult prefetcher_take(Prefetcher *prefetcher, const char *path);
