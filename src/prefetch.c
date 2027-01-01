#include "prefetch.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct PrefetchSlot {
  pthread_t thread;
  pthread_mutex_t mutex;
  pthread_cond_t cond;
  char *target_path;
  uint64_t generation;
  bool pending;
  bool done;
  bool success;
  bool stop;
  bool mutex_ready;
  bool cond_ready;
  bool started;
  Image image;
} PrefetchSlot;

typedef struct Prefetcher {
  PrefetchSlot slots[PREFETCH_SLOT_COUNT];
} Prefetcher;

static char *duplicate_string(const char *text) {
  const size_t length = strlen(text) + 1;
  char *copy = malloc(length);
  if (copy != nullptr) { memcpy(copy, text, length); }
  return copy;
}

static void *worker_main(void *arg) {
  PrefetchSlot *slot = arg;

  for (;;) {
    pthread_mutex_lock(&slot->mutex);
    while (!slot->stop && !slot->pending) { pthread_cond_wait(&slot->cond, &slot->mutex); }
    if (slot->stop) {
      pthread_mutex_unlock(&slot->mutex);
      break;
    }

    slot->pending = false;
    const uint64_t generation = slot->generation;
    char *path = slot->target_path == nullptr ? nullptr : duplicate_string(slot->target_path);
    pthread_mutex_unlock(&slot->mutex);

    Image image = {};
    bool success = false;
    if (path != nullptr) {
      ImageLoadResult loaded = image_load(path);
      if (loaded.success) {
        image = loaded.image;
        success = true;
      } else {
        bigeye_error_free(loaded.error);
      }
    }

    pthread_mutex_lock(&slot->mutex);
    if (success && generation == slot->generation && slot->target_path != nullptr) {
      slot->image = image;
      slot->success = true;
    } else {
      image_free(&image);
      success = false;
    }
    if (generation == slot->generation && slot->target_path != nullptr) {
      slot->done = true;
      slot->success = success;
    }
    pthread_cond_broadcast(&slot->cond);
    pthread_mutex_unlock(&slot->mutex);

    free(path);
  }

  return nullptr;
}

PrefetcherCreateResult prefetcher_create(void) {
  PrefetcherCreateResult result = {};
  Prefetcher *prefetcher = malloc(sizeof(*prefetcher));
  if (prefetcher == nullptr) {
    result.error = bigeye_error_create("out of memory");
    return result;
  }
  *prefetcher = (Prefetcher){};

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (pthread_mutex_init(&slot->mutex, nullptr) != 0) {
      prefetcher_destroy(prefetcher);
      result.error = bigeye_error_create("failed to initialize prefetch mutex");
      return result;
    }
    slot->mutex_ready = true;
    if (pthread_cond_init(&slot->cond, nullptr) != 0) {
      prefetcher_destroy(prefetcher);
      result.error = bigeye_error_create("failed to initialize prefetch condition variable");
      return result;
    }
    slot->cond_ready = true;
  }

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (pthread_create(&slot->thread, nullptr, worker_main, slot) != 0) {
      prefetcher_destroy(prefetcher);
      result.error = bigeye_error_create("failed to create prefetch thread");
      return result;
    }
    slot->started = true;
  }

  result.success = true;
  result.prefetcher = prefetcher;
  return result;
}

void prefetcher_destroy(Prefetcher *prefetcher) {
  if (prefetcher == nullptr) { return; }

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (!slot->mutex_ready) { continue; }
    pthread_mutex_lock(&slot->mutex);
    slot->stop = true;
    if (slot->cond_ready) { pthread_cond_broadcast(&slot->cond); }
    pthread_mutex_unlock(&slot->mutex);
  }

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (slot->started) { pthread_join(slot->thread, nullptr); }
    free(slot->target_path);
    image_free(&slot->image);
    if (slot->cond_ready) { pthread_cond_destroy(&slot->cond); }
    if (slot->mutex_ready) { pthread_mutex_destroy(&slot->mutex); }
  }

  free(prefetcher);
}

PrefetcherRequestResult prefetcher_request(Prefetcher *prefetcher, size_t slot_index, const char *path) {
  PrefetcherRequestResult result = {};
  if (prefetcher == nullptr || slot_index >= PREFETCH_SLOT_COUNT) {
    result.error = bigeye_error_create("invalid prefetch slot");
    return result;
  }

  char *copy = nullptr;
  if (path != nullptr) {
    copy = duplicate_string(path);
    if (copy == nullptr) {
      result.error = bigeye_error_create("out of memory");
      return result;
    }
  }

  PrefetchSlot *slot = &prefetcher->slots[slot_index];
  pthread_mutex_lock(&slot->mutex);
  if (path == nullptr) {
    slot->generation++;
    free(slot->target_path);
    slot->target_path = nullptr;
    if (slot->done && slot->success) { image_free(&slot->image); }
    slot->image = (Image){};
    slot->pending = false;
    slot->done = false;
    slot->success = false;
    pthread_mutex_unlock(&slot->mutex);
    result.success = true;
    return result;
  }

  if (slot->target_path != nullptr && strcmp(slot->target_path, path) == 0) {
    pthread_mutex_unlock(&slot->mutex);
    free(copy);
    result.success = true;
    return result;
  }

  slot->generation++;
  free(slot->target_path);
  slot->target_path = copy;
  if (slot->done && slot->success) { image_free(&slot->image); }
  slot->image = (Image){};
  slot->done = false;
  slot->success = false;
  slot->pending = true;
  pthread_cond_broadcast(&slot->cond);
  pthread_mutex_unlock(&slot->mutex);

  result.success = true;
  return result;
}

PrefetcherTakeResult prefetcher_take(Prefetcher *prefetcher, const char *path) {
  PrefetcherTakeResult result = {};
  if (prefetcher == nullptr || path == nullptr) {
    result.error = bigeye_error_create("invalid prefetch request");
    return result;
  }

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    pthread_mutex_lock(&slot->mutex);
    if (slot->target_path == nullptr || strcmp(slot->target_path, path) != 0) {
      pthread_mutex_unlock(&slot->mutex);
      continue;
    }

    while (!slot->done) { pthread_cond_wait(&slot->cond, &slot->mutex); }
    const bool success = slot->success;
    if (success) {
      result.success = true;
      result.image = slot->image;
      slot->image = (Image){};
    } else {
      result.error = bigeye_error_create("failed to decode prefetched image");
    }

    slot->generation++;
    free(slot->target_path);
    slot->target_path = nullptr;
    slot->image = (Image){};
    slot->pending = false;
    slot->done = false;
    slot->success = false;
    pthread_mutex_unlock(&slot->mutex);
    return result;
  }

  result.error = bigeye_error_create("image not prefetched");
  return result;
}
