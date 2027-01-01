#include "image.h"
#include "navigator.h"
#include "prefetch.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ZOOM_STEP 1.1f
#define ZOOM_MIN 0.01f
#define ZOOM_MAX 1024.0f

static constexpr float DRAG_SENSITIVITY = 2.5f;

typedef enum ViewMode {
  VIEW_MODE_ACTUAL,
  VIEW_MODE_FIT,
  VIEW_MODE_FIT_WIDTH,
} ViewMode;

typedef struct Viewer {
  Navigator navigator;
  Prefetcher *prefetcher;
  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *texture;
  int image_width;
  int image_height;
  ViewMode view_mode;
  float view_center_x;
  float view_center_y;
  float zoom_scale;
  bool dragging;
  float drag_x;
  float drag_y;
  bool sdl_initialized;
  bool running;
} Viewer;

static void print_usage(const char *program);
static bool init_viewer(Viewer *viewer, const char *path);
static bool init_sdl(Viewer *viewer, const char *title);
static bool load_image(const char *path, Image *image);
static bool take_prefetched_image(Prefetcher *prefetcher, const char *path, Image *image);
static bool create_texture_from_image(SDL_Renderer *renderer, const Image *image, SDL_Texture **texture);
static void reset_view(Viewer *viewer);
static void clamp_view(Viewer *viewer);
static float fit_scale(const Viewer *viewer, int output_width, int output_height);
static float fit_width_scale(const Viewer *viewer, int output_width);
static float view_scale(const Viewer *viewer, int output_width, int output_height);
static void view_scale_and_offset(const Viewer *viewer, int output_width, int output_height, float *scale, float *offset_x,
                                  float *offset_y);
static void set_actual_size(Viewer *viewer);
static void set_actual_size_at(Viewer *viewer, float anchor_x, float anchor_y);
static void set_actual_size_window_point(Viewer *viewer, float window_x, float window_y);
static void toggle_view_mode_at(Viewer *viewer, float anchor_x, float anchor_y);
static void toggle_view_mode_center(Viewer *viewer);
static void toggle_view_mode_window_point(Viewer *viewer, float window_x, float window_y);
static void zoom_at(Viewer *viewer, float anchor_x, float anchor_y, float factor);
static void zoom_center(Viewer *viewer, float factor);
static void zoom_window_point(Viewer *viewer, float window_x, float window_y, float factor);
static void start_drag(Viewer *viewer, float window_x, float window_y);
static void update_drag(Viewer *viewer, float window_x, float window_y);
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
      } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        if (event.button.clicks >= 2 && event.button.clicks % 2 == 0) {
          viewer.dragging = false;
          toggle_view_mode_window_point(&viewer, event.button.x, event.button.y);
        } else if (event.button.clicks <= 1) {
          start_drag(&viewer, event.button.x, event.button.y);
        } else {
          viewer.dragging = false;
        }
      } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_MIDDLE) {
        set_actual_size_window_point(&viewer, event.button.x, event.button.y);
      } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
        viewer.dragging = false;
      } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
        if ((event.motion.state & SDL_BUTTON_LMASK) == 0) {
          viewer.dragging = false;
        } else {
          update_drag(&viewer, event.motion.x, event.motion.y);
        }
      } else if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.y != 0.0f) {
        zoom_window_point(&viewer, event.wheel.mouse_x, event.wheel.mouse_y, powf(ZOOM_STEP, event.wheel.y));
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
  reset_view(viewer);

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

static void reset_view(Viewer *viewer) {
  viewer->view_center_x = (float)viewer->image_width / 2.0f;
  viewer->view_center_y = (float)viewer->image_height / 2.0f;
  viewer->zoom_scale = 1.0f;
  viewer->dragging = false;

  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0 ||
      (viewer->image_width <= output_width && viewer->image_height <= output_height)) {
    viewer->view_mode = VIEW_MODE_ACTUAL;
  } else {
    viewer->view_mode = VIEW_MODE_FIT;
  }
}

static void clamp_view(Viewer *viewer) {
  if (viewer->view_mode == VIEW_MODE_FIT) { return; }

  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }
  const float scale = view_scale(viewer, output_width, output_height);

  if ((float)viewer->image_width * scale > (float)output_width) {
    const float half_view = (float)output_width / 2.0f / scale;
    const float min_x = half_view;
    const float max_x = (float)viewer->image_width - half_view;
    if (viewer->view_center_x < min_x) { viewer->view_center_x = min_x; }
    if (viewer->view_center_x > max_x) { viewer->view_center_x = max_x; }
  } else {
    viewer->view_center_x = (float)viewer->image_width / 2.0f;
  }

  if ((float)viewer->image_height * scale > (float)output_height) {
    const float half_view = (float)output_height / 2.0f / scale;
    const float min_y = half_view;
    const float max_y = (float)viewer->image_height - half_view;
    if (viewer->view_center_y < min_y) { viewer->view_center_y = min_y; }
    if (viewer->view_center_y > max_y) { viewer->view_center_y = max_y; }
  } else {
    viewer->view_center_y = (float)viewer->image_height / 2.0f;
  }
}

static float fit_scale(const Viewer *viewer, int output_width, int output_height) {
  const float scale_x = (float)output_width / (float)viewer->image_width;
  const float scale_y = (float)output_height / (float)viewer->image_height;
  return scale_x < scale_y ? scale_x : scale_y;
}

static float fit_width_scale(const Viewer *viewer, int output_width) { return (float)output_width / (float)viewer->image_width; }

static float view_scale(const Viewer *viewer, int output_width, int output_height) {
  switch (viewer->view_mode) {
  case VIEW_MODE_FIT: return fit_scale(viewer, output_width, output_height);
  case VIEW_MODE_FIT_WIDTH: return fit_width_scale(viewer, output_width);
  case VIEW_MODE_ACTUAL: return viewer->zoom_scale;
  }
  return viewer->zoom_scale;
}

static void view_scale_and_offset(const Viewer *viewer, int output_width, int output_height, float *scale, float *offset_x,
                                  float *offset_y) {
  switch (viewer->view_mode) {
  case VIEW_MODE_FIT:
    *scale = fit_scale(viewer, output_width, output_height);
    *offset_x = ((float)output_width - (float)viewer->image_width * *scale) / 2.0f;
    *offset_y = ((float)output_height - (float)viewer->image_height * *scale) / 2.0f;
    break;
  case VIEW_MODE_FIT_WIDTH:
    *scale = fit_width_scale(viewer, output_width);
    *offset_x = ((float)output_width - (float)viewer->image_width * *scale) / 2.0f;
    *offset_y = (float)output_height / 2.0f - viewer->view_center_y * *scale;
    break;
  case VIEW_MODE_ACTUAL:
  default:
    *scale = viewer->zoom_scale;
    *offset_x = (float)output_width / 2.0f - viewer->view_center_x * *scale;
    *offset_y = (float)output_height / 2.0f - viewer->view_center_y * *scale;
    break;
  }
}

static void set_fit_view(Viewer *viewer) {
  viewer->view_mode = VIEW_MODE_FIT;
  viewer->view_center_x = (float)viewer->image_width / 2.0f;
  viewer->view_center_y = (float)viewer->image_height / 2.0f;
  viewer->zoom_scale = 1.0f;
  viewer->dragging = false;
}

static void set_actual_size(Viewer *viewer) {
  if (viewer->view_mode == VIEW_MODE_ACTUAL) {
    set_fit_view(viewer);
    return;
  }

  viewer->view_mode = VIEW_MODE_ACTUAL;
  viewer->zoom_scale = 1.0f;
  viewer->view_center_x = (float)viewer->image_width / 2.0f;
  viewer->view_center_y = (float)viewer->image_height / 2.0f;
  viewer->dragging = false;
  clamp_view(viewer);
}

static void set_actual_size_at(Viewer *viewer, float anchor_x, float anchor_y) {
  if (viewer->view_mode == VIEW_MODE_ACTUAL) {
    set_fit_view(viewer);
    return;
  }

  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    set_actual_size(viewer);
    return;
  }

  float scale = 1.0f;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  view_scale_and_offset(viewer, output_width, output_height, &scale, &offset_x, &offset_y);
  const float image_x = (anchor_x - offset_x) / scale;
  const float image_y = (anchor_y - offset_y) / scale;

  const float actual_offset_x = anchor_x - image_x;
  const float actual_offset_y = anchor_y - image_y;
  viewer->view_center_x = (float)output_width / 2.0f - actual_offset_x;
  viewer->view_center_y = (float)output_height / 2.0f - actual_offset_y;
  viewer->zoom_scale = 1.0f;
  viewer->view_mode = VIEW_MODE_ACTUAL;
  viewer->dragging = false;
  clamp_view(viewer);
}

static void set_actual_size_window_point(Viewer *viewer, float window_x, float window_y) {
  float anchor_x = 0.0f;
  float anchor_y = 0.0f;
  if (!SDL_RenderCoordinatesFromWindow(viewer->renderer, window_x, window_y, &anchor_x, &anchor_y)) {
    set_actual_size(viewer);
    return;
  }
  set_actual_size_at(viewer, anchor_x, anchor_y);
}

static void toggle_view_mode_at(Viewer *viewer, float anchor_x, float anchor_y) {
  (void)anchor_x;
  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }

  if (viewer->view_mode != VIEW_MODE_FIT) {
    viewer->view_mode = VIEW_MODE_FIT;
    viewer->view_center_x = (float)viewer->image_width / 2.0f;
    viewer->view_center_y = (float)viewer->image_height / 2.0f;
    viewer->zoom_scale = 1.0f;
    viewer->dragging = false;
    return;
  }

  float scale = 1.0f;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  view_scale_and_offset(viewer, output_width, output_height, &scale, &offset_x, &offset_y);
  const float image_y = (anchor_y - offset_y) / scale;

  const float new_scale = fit_width_scale(viewer, output_width);
  const float new_offset_y = anchor_y - image_y * new_scale;
  viewer->view_center_x = (float)viewer->image_width / 2.0f;
  viewer->view_center_y = ((float)output_height / 2.0f - new_offset_y) / new_scale;
  viewer->zoom_scale = new_scale;
  viewer->view_mode = VIEW_MODE_FIT_WIDTH;
  viewer->dragging = false;
  clamp_view(viewer);
}

static void toggle_view_mode_center(Viewer *viewer) {
  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }
  toggle_view_mode_at(viewer, (float)output_width / 2.0f, (float)output_height / 2.0f);
}

static void toggle_view_mode_window_point(Viewer *viewer, float window_x, float window_y) {
  float anchor_x = 0.0f;
  float anchor_y = 0.0f;
  if (!SDL_RenderCoordinatesFromWindow(viewer->renderer, window_x, window_y, &anchor_x, &anchor_y)) {
    toggle_view_mode_center(viewer);
    return;
  }
  toggle_view_mode_at(viewer, anchor_x, anchor_y);
}

static void zoom_at(Viewer *viewer, float anchor_x, float anchor_y, float factor) {
  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }

  float scale = 1.0f;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  view_scale_and_offset(viewer, output_width, output_height, &scale, &offset_x, &offset_y);

  const float image_x = (anchor_x - offset_x) / scale;
  const float image_y = (anchor_y - offset_y) / scale;
  float new_scale = scale * factor;
  if (new_scale < ZOOM_MIN) { new_scale = ZOOM_MIN; }
  if (new_scale > ZOOM_MAX) { new_scale = ZOOM_MAX; }
  if (new_scale == scale) { return; }

  const float new_offset_x = anchor_x - image_x * new_scale;
  const float new_offset_y = anchor_y - image_y * new_scale;
  viewer->view_center_x = ((float)output_width / 2.0f - new_offset_x) / new_scale;
  viewer->view_center_y = ((float)output_height / 2.0f - new_offset_y) / new_scale;
  viewer->zoom_scale = new_scale;
  viewer->view_mode = VIEW_MODE_ACTUAL;
  viewer->dragging = false;
  clamp_view(viewer);
}

static void zoom_center(Viewer *viewer, float factor) {
  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }
  zoom_at(viewer, (float)output_width / 2.0f, (float)output_height / 2.0f, factor);
}

static void zoom_window_point(Viewer *viewer, float window_x, float window_y, float factor) {
  float anchor_x = 0.0f;
  float anchor_y = 0.0f;
  if (!SDL_RenderCoordinatesFromWindow(viewer->renderer, window_x, window_y, &anchor_x, &anchor_y)) {
    zoom_center(viewer, factor);
    return;
  }
  zoom_at(viewer, anchor_x, anchor_y, factor);
}

static void start_drag(Viewer *viewer, float window_x, float window_y) {
  if (viewer->view_mode == VIEW_MODE_FIT) { return; }

  int output_width = 0;
  int output_height = 0;
  if (!SDL_GetRenderOutputSize(viewer->renderer, &output_width, &output_height) || output_width <= 0 || output_height <= 0) {
    return;
  }
  const float scale = view_scale(viewer, output_width, output_height);
  if ((float)viewer->image_width * scale <= (float)output_width && (float)viewer->image_height * scale <= (float)output_height) {
    return;
  }

  float x = 0.0f;
  float y = 0.0f;
  if (!SDL_RenderCoordinatesFromWindow(viewer->renderer, window_x, window_y, &x, &y)) { return; }
  viewer->dragging = true;
  viewer->drag_x = x;
  viewer->drag_y = y;
}

static void update_drag(Viewer *viewer, float window_x, float window_y) {
  if (!viewer->dragging) { return; }

  float x = 0.0f;
  float y = 0.0f;
  if (!SDL_RenderCoordinatesFromWindow(viewer->renderer, window_x, window_y, &x, &y)) { return; }
  const float delta_x = x - viewer->drag_x;
  const float delta_y = y - viewer->drag_y;
  viewer->drag_x = x;
  viewer->drag_y = y;

  const float scale = viewer->zoom_scale;
  viewer->view_center_x -= delta_x * DRAG_SENSITIVITY / scale;
  viewer->view_center_y -= delta_y * DRAG_SENSITIVITY / scale;
  clamp_view(viewer);
}

static void handle_key(Viewer *viewer, SDL_Keycode key) {
  switch (key) {
  case SDLK_Q: viewer->running = false; break;
  case SDLK_S: set_actual_size(viewer); break;
  case SDLK_SPACE: toggle_view_mode_center(viewer); break;
  case SDLK_EQUALS:
  case SDLK_PLUS:
  case SDLK_KP_PLUS: zoom_center(viewer, ZOOM_STEP); break;
  case SDLK_MINUS:
  case SDLK_KP_MINUS: zoom_center(viewer, 1.0f / ZOOM_STEP); break;
  case SDLK_BACKSPACE:
  case SDLK_SLASH:
  case SDLK_0:
  case SDLK_KP_0:
  case SDLK_PERIOD: reset_view(viewer); break;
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
    reset_view(viewer);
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
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  view_scale_and_offset(viewer, output_width, output_height, &scale, &offset_x, &offset_y);

  const SDL_FRect dest = {
      .x = offset_x,
      .y = offset_y,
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
