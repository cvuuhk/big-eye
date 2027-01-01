#include "image.h"
#include "navigator.h"
#include "prefetch.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static void print_usage(const char *program) { fprintf(stderr, "usage: %s <image.png>\n", program); }

static void request_prefetch(Prefetcher *prefetcher, size_t slot, const char *path) {
  PrefetcherRequestResult result = prefetcher_request(prefetcher, slot, path);
  if (!result.success) { bigeye_error_free(result.error); }
}

static void update_prefetch(Prefetcher *prefetcher, const Navigator *navigator) {
  if (navigator->count <= 1) {
    request_prefetch(prefetcher, 0, nullptr);
    request_prefetch(prefetcher, 1, nullptr);
    return;
  }

  const char *prev_path = navigator_peek(navigator, -1);
  const char *next_path = navigator_peek(navigator, 1);
  if (prev_path != nullptr && next_path != nullptr && strcmp(prev_path, next_path) == 0) {
    request_prefetch(prefetcher, 0, prev_path);
    request_prefetch(prefetcher, 1, nullptr);
  } else {
    request_prefetch(prefetcher, 0, prev_path);
    request_prefetch(prefetcher, 1, next_path);
  }
}

static bool switch_image(Navigator *navigator, Prefetcher *prefetcher, int direction, SDL_Renderer *renderer, SDL_Window *window,
                         SDL_Texture **texture, int *image_width, int *image_height) {
  if (navigator->count <= 1) { return false; }

  for (size_t attempt = 0; attempt < navigator->count; ++attempt) {
    const char *path = direction > 0 ? navigator_next(navigator) : navigator_prev(navigator);
    Image image = {};
    PrefetcherTakeResult prefetched = prefetcher_take(prefetcher, path);
    if (prefetched.success) {
      image = prefetched.image;
    } else {
      bigeye_error_free(prefetched.error);
      ImageLoadResult loaded = image_load(path);
      if (!loaded.success) {
        fprintf(stderr, "failed to load %s: %s\n", path, loaded.error->message);
        bigeye_error_free(loaded.error);
        continue;
      }
      image = loaded.image;
    }

    SDL_Texture *new_texture =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, image.width, image.height);
    if (new_texture == nullptr) {
      fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
      image_free(&image);
      continue;
    }

    if (!SDL_UpdateTexture(new_texture, nullptr, image.pixels, image.width * 4)) {
      fprintf(stderr, "SDL_UpdateTexture failed: %s\n", SDL_GetError());
      SDL_DestroyTexture(new_texture);
      image_free(&image);
      continue;
    }

    SDL_DestroyTexture(*texture);
    *texture = new_texture;
    *image_width = image.width;
    *image_height = image.height;
    image_free(&image);
    SDL_SetWindowTitle(window, path);
    return true;
  }

  return false;
}

int main(int argc, char *argv[]) {
  if (argc != 2) {
    print_usage(argv[0]);
    return 2;
  }

  const char *path = argv[1];
  NavigatorInitResult navigator_result = navigator_init(path);
  if (!navigator_result.success) {
    fprintf(stderr, "failed to scan %s: %s\n", path, navigator_result.error->message);
    bigeye_error_free(navigator_result.error);
    return 1;
  }
  Navigator navigator = navigator_result.navigator;

  const char *current_path = navigator_current(&navigator);
  ImageLoadResult image_result = image_load(current_path);
  if (!image_result.success) {
    fprintf(stderr, "failed to load %s: %s\n", current_path, image_result.error->message);
    bigeye_error_free(image_result.error);
    navigator_free(&navigator);
    return 1;
  }
  Image image = image_result.image;
  int image_width = image.width;
  int image_height = image.height;

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    image_free(&image);
    navigator_free(&navigator);
    return 1;
  }

  SDL_Window *window = SDL_CreateWindow("big-eye", 1, 1, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (window == nullptr) {
    fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    SDL_Quit();
    image_free(&image);
    navigator_free(&navigator);
    return 1;
  }
  SDL_SetWindowTitle(window, current_path);

  SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
  if (renderer == nullptr) {
    fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    navigator_free(&navigator);
    return 1;
  }

  SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, image_width, image_height);
  if (texture == nullptr) {
    fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    navigator_free(&navigator);
    return 1;
  }

  if (!SDL_UpdateTexture(texture, nullptr, image.pixels, image_width * 4)) {
    fprintf(stderr, "SDL_UpdateTexture failed: %s\n", SDL_GetError());
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    navigator_free(&navigator);
    return 1;
  }
  image_free(&image);

  PrefetcherCreateResult prefetcher_result = prefetcher_create();
  if (!prefetcher_result.success) {
    fprintf(stderr, "prefetcher_create failed: %s\n", prefetcher_result.error->message);
    bigeye_error_free(prefetcher_result.error);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    navigator_free(&navigator);
    return 1;
  }
  Prefetcher *prefetcher = prefetcher_result.prefetcher;
  update_prefetch(prefetcher, &navigator);

  bool running = true;
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) {
        running = false;
      } else if (event.type == SDL_EVENT_KEY_DOWN) {
        switch (event.key.key) {
        case SDLK_Q: running = false; break;
        case SDLK_J:
        case SDLK_L:
        case SDLK_N:
          if (switch_image(&navigator, prefetcher, 1, renderer, window, &texture, &image_width, &image_height)) {
            update_prefetch(prefetcher, &navigator);
          }
          break;
        case SDLK_K:
        case SDLK_H:
        case SDLK_P:
          if (switch_image(&navigator, prefetcher, -1, renderer, window, &texture, &image_width, &image_height)) {
            update_prefetch(prefetcher, &navigator);
          }
          break;
        default: break;
        }
      }
    }

    int output_width = 0;
    int output_height = 0;
    if (!SDL_GetRenderOutputSize(renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
      output_width = image_width;
      output_height = image_height;
    }

    float scale = 1.0f;
    if (image_width > output_width || image_height > output_height) {
      const float scale_x = (float)output_width / (float)image_width;
      const float scale_y = (float)output_height / (float)image_height;
      scale = scale_x < scale_y ? scale_x : scale_y;
    }

    const SDL_FRect dest = {
        .x = ((float)output_width - (float)image_width * scale) / 2.0f,
        .y = ((float)output_height - (float)image_height * scale) / 2.0f,
        .w = (float)image_width * scale,
        .h = (float)image_height * scale,
    };

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, nullptr, &dest);
    SDL_RenderPresent(renderer);
  }

  prefetcher_destroy(prefetcher);
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  navigator_free(&navigator);
  return 0;
}
