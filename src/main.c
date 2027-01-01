#include "image.h"
#include "navigator.h"
#include "prefetch.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

typedef struct Viewer {
  Navigator navigator;
  Prefetcher *prefetcher;
  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *texture;
  int image_width;
  int image_height;
  bool sdl_initialized;
  bool running;
} Viewer;

static void print_usage(const char *program);
static bool init_viewer(Viewer *viewer, const char *path);
static bool init_sdl(Viewer *viewer, const char *title);
static bool load_image(const char *path, Image *image);
static bool take_prefetched_image(Prefetcher *prefetcher, const char *path, Image *image);
static bool create_texture_from_image(SDL_Renderer *renderer, const Image *image, SDL_Texture **texture);
static void handle_key(Viewer *viewer, SDL_Keycode key);
static void switch_image(Viewer *viewer, int direction);
static void update_prefetch(Viewer *viewer);
static void request_prefetch(Prefetcher *prefetcher, size_t slot, const char *path);
static void render_frame(Viewer *viewer);
static void destroy_viewer(Viewer *viewer);

int main(int argc, char *argv[]) {
  if (argc != 2) {
    print_usage(argv[0]);
    return 2;
  }

  Viewer viewer = {};
  if (!init_viewer(&viewer, argv[1])) {
    destroy_viewer(&viewer);
    return 1;
  }

  update_prefetch(&viewer);
  viewer.running = true;
  while (viewer.running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) {
        viewer.running = false;
      } else if (event.type == SDL_EVENT_KEY_DOWN) {
        handle_key(&viewer, event.key.key);
      }
    }
    render_frame(&viewer);
  }

  destroy_viewer(&viewer);
  return 0;
}

static void print_usage(const char *program) { fprintf(stderr, "usage: %s <image.png>\n", program); }

static bool init_viewer(Viewer *viewer, const char *path) {
  NavigatorInitResult navigator_result = navigator_init(path);
  if (!navigator_result.success) {
    fprintf(stderr, "failed to scan %s: %s\n", path, navigator_result.error->message);
    bigeye_error_free(navigator_result.error);
    return false;
  }
  viewer->navigator = navigator_result.navigator;

  const char *current_path = navigator_current(&viewer->navigator);
  Image image = {};
  if (!load_image(current_path, &image)) { return false; }
  viewer->image_width = image.width;
  viewer->image_height = image.height;

  if (!init_sdl(viewer, current_path)) {
    image_free(&image);
    return false;
  }
  if (!create_texture_from_image(viewer->renderer, &image, &viewer->texture)) {
    image_free(&image);
    return false;
  }
  image_free(&image);

  PrefetcherCreateResult prefetcher_result = prefetcher_create();
  if (!prefetcher_result.success) {
    fprintf(stderr, "prefetcher_create failed: %s\n", prefetcher_result.error->message);
    bigeye_error_free(prefetcher_result.error);
    return false;
  }
  viewer->prefetcher = prefetcher_result.prefetcher;
  return true;
}

static bool init_sdl(Viewer *viewer, const char *title) {
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return false;
  }
  viewer->sdl_initialized = true;

  viewer->window = SDL_CreateWindow("big-eye", 1, 1, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (viewer->window == nullptr) {
    fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    return false;
  }
  SDL_SetWindowTitle(viewer->window, title);

  viewer->renderer = SDL_CreateRenderer(viewer->window, nullptr);
  if (viewer->renderer == nullptr) {
    fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
    return false;
  }
  return true;
}

static bool load_image(const char *path, Image *image) {
  ImageLoadResult result = image_load(path);
  if (!result.success) {
    fprintf(stderr, "failed to load %s: %s\n", path, result.error->message);
    bigeye_error_free(result.error);
    return false;
  }
  *image = result.image;
  return true;
}

static bool take_prefetched_image(Prefetcher *prefetcher, const char *path, Image *image) {
  PrefetcherTakeResult result = prefetcher_take(prefetcher, path);
  if (!result.success) {
    bigeye_error_free(result.error);
    return false;
  }
  *image = result.image;
  return true;
}

static bool create_texture_from_image(SDL_Renderer *renderer, const Image *image, SDL_Texture **texture) {
  SDL_Texture *new_texture =
      SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, image->width, image->height);
  if (new_texture == nullptr) {
    fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
    return false;
  }
  if (!SDL_UpdateTexture(new_texture, nullptr, image->pixels, image->width * 4)) {
    fprintf(stderr, "SDL_UpdateTexture failed: %s\n", SDL_GetError());
    SDL_DestroyTexture(new_texture);
    return false;
  }
  *texture = new_texture;
  return true;
}

static void handle_key(Viewer *viewer, SDL_Keycode key) {
  switch (key) {
  case SDLK_Q: viewer->running = false; break;
  case SDLK_J:
  case SDLK_L:
  case SDLK_N: switch_image(viewer, 1); break;
  case SDLK_K:
  case SDLK_H:
  case SDLK_P: switch_image(viewer, -1); break;
  default: break;
  }
}

static void switch_image(Viewer *viewer, int direction) {
  if (viewer->navigator.count <= 1) { return; }

  for (size_t attempt = 0; attempt < viewer->navigator.count; ++attempt) {
    const char *path = direction > 0 ? navigator_next(&viewer->navigator) : navigator_prev(&viewer->navigator);
    Image image = {};
    if (!take_prefetched_image(viewer->prefetcher, path, &image) && !load_image(path, &image)) { continue; }

    SDL_Texture *new_texture = nullptr;
    if (!create_texture_from_image(viewer->renderer, &image, &new_texture)) {
      image_free(&image);
      continue;
    }

    SDL_DestroyTexture(viewer->texture);
    viewer->texture = new_texture;
    viewer->image_width = image.width;
    viewer->image_height = image.height;
    image_free(&image);
    SDL_SetWindowTitle(viewer->window, path);
    update_prefetch(viewer);
    return;
  }
}

static void request_prefetch(Prefetcher *prefetcher, size_t slot, const char *path) {
  PrefetcherRequestResult result = prefetcher_request(prefetcher, slot, path);
  if (!result.success) { bigeye_error_free(result.error); }
}

static void update_prefetch(Viewer *viewer) {
  if (viewer->navigator.count <= 1) {
    request_prefetch(viewer->prefetcher, 0, nullptr);
    request_prefetch(viewer->prefetcher, 1, nullptr);
    return;
  }

  const char *prev_path = navigator_peek(&viewer->navigator, -1);
  const char *next_path = navigator_peek(&viewer->navigator, 1);
  if (prev_path != nullptr && next_path != nullptr && strcmp(prev_path, next_path) == 0) {
    request_prefetch(viewer->prefetcher, 0, prev_path);
    request_prefetch(viewer->prefetcher, 1, nullptr);
  } else {
    request_prefetch(viewer->prefetcher, 0, prev_path);
    request_prefetch(viewer->prefetcher, 1, next_path);
  }
}

static void render_frame(Viewer *viewer) {
  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    output_width = viewer->image_width;
    output_height = viewer->image_height;
  }

  float scale = 1.0f;
  if (viewer->image_width > output_width || viewer->image_height > output_height) {
    const float scale_x = (float)output_width / (float)viewer->image_width;
    const float scale_y = (float)output_height / (float)viewer->image_height;
    scale = scale_x < scale_y ? scale_x : scale_y;
  }

  const SDL_FRect dest = {
      .x = ((float)output_width - (float)viewer->image_width * scale) / 2.0f,
      .y = ((float)output_height - (float)viewer->image_height * scale) / 2.0f,
      .w = (float)viewer->image_width * scale,
      .h = (float)viewer->image_height * scale,
  };

  SDL_SetRenderDrawColor(viewer->renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
  SDL_RenderClear(viewer->renderer);
  SDL_RenderTexture(viewer->renderer, viewer->texture, nullptr, &dest);
  SDL_RenderPresent(viewer->renderer);
}

static void destroy_viewer(Viewer *viewer) {
  prefetcher_destroy(viewer->prefetcher);
  if (viewer->texture != nullptr) { SDL_DestroyTexture(viewer->texture); }
  if (viewer->renderer != nullptr) { SDL_DestroyRenderer(viewer->renderer); }
  if (viewer->window != nullptr) { SDL_DestroyWindow(viewer->window); }
  if (viewer->sdl_initialized) { SDL_Quit(); }
  navigator_free(&viewer->navigator);
  *viewer = (Viewer){};
}
