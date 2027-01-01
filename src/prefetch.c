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
  PrefetchSlot slots[2];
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
      BigEyeError *error = image_load(path, &image);
      success = error == nullptr;
      bigeye_error_free(error);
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

bool prefetcher_create(Prefetcher **out) {
  *out = nullptr;
  Prefetcher *prefetcher = malloc(sizeof(*prefetcher));
  if (prefetcher == nullptr) { return false; }
  *prefetcher = (Prefetcher){};

  for (size_t i = 0; i < 2; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (pthread_mutex_init(&slot->mutex, nullptr) != 0) {
      prefetcher_destroy(prefetcher);
      return false;
    }
    slot->mutex_ready = true;
    if (pthread_cond_init(&slot->cond, nullptr) != 0) {
      prefetcher_destroy(prefetcher);
      return false;
    }
    slot->cond_ready = true;
  }

  for (size_t i = 0; i < 2; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (pthread_create(&slot->thread, nullptr, worker_main, slot) != 0) {
      prefetcher_destroy(prefetcher);
      return false;
    }
    slot->started = true;
  }

  *out = prefetcher;
  return true;
}

void prefetcher_destroy(Prefetcher *prefetcher) {
  if (prefetcher == nullptr) { return; }

  for (size_t i = 0; i < 2; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (!slot->mutex_ready) { continue; }
    pthread_mutex_lock(&slot->mutex);
    slot->stop = true;
    if (slot->cond_ready) { pthread_cond_broadcast(&slot->cond); }
    pthread_mutex_unlock(&slot->mutex);
  }

  for (size_t i = 0; i < 2; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    if (slot->started) { pthread_join(slot->thread, nullptr); }
    free(slot->target_path);
    image_free(&slot->image);
    if (slot->cond_ready) { pthread_cond_destroy(&slot->cond); }
    if (slot->mutex_ready) { pthread_mutex_destroy(&slot->mutex); }
  }

  free(prefetcher);
}

void prefetcher_request(Prefetcher *prefetcher, size_t slot_index, const char *path) {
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
    return;
  }

  if (slot->target_path != nullptr && strcmp(slot->target_path, path) == 0) {
    pthread_mutex_unlock(&slot->mutex);
    return;
  }

  slot->generation++;
  free(slot->target_path);
  slot->target_path = duplicate_string(path);
  if (slot->done && slot->success) { image_free(&slot->image); }
  slot->image = (Image){};
  slot->done = false;
  slot->success = false;
  slot->pending = slot->target_path != nullptr;
  pthread_cond_broadcast(&slot->cond);
  pthread_mutex_unlock(&slot->mutex);
}

PrefetchResult prefetcher_take(Prefetcher *prefetcher, const char *path, Image *image) {
  *image = (Image){};

  for (size_t i = 0; i < 2; ++i) {
    PrefetchSlot *slot = &prefetcher->slots[i];
    pthread_mutex_lock(&slot->mutex);
    if (slot->target_path == nullptr || strcmp(slot->target_path, path) != 0) {
      pthread_mutex_unlock(&slot->mutex);
      continue;
    }

    while (!slot->done) { pthread_cond_wait(&slot->cond, &slot->mutex); }
    const bool success = slot->success;
    if (success) {
      *image = slot->image;
      slot->image = (Image){};
    }

    slot->generation++;
    free(slot->target_path);
    slot->target_path = nullptr;
    slot->image = (Image){};
    slot->pending = false;
    slot->done = false;
    slot->success = false;
    pthread_mutex_unlock(&slot->mutex);
    return success ? PREFETCH_READY : PREFETCH_FAILED;
  }

  return PREFETCH_NOT_FOUND;
}
