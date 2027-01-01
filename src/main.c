#include "image.h"
#include "navigator.h"
#include "prefetch.h"
#include "yazi.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
  int texture_width;
  int texture_height;
  int image_width;
  int image_height;
  int rvx;
  int rvy;
  int dvx;
  int dvy;
  ViewMode view_mode;
  float view_center_x;
  float view_center_y;
  float zoom_scale;
  bool dragging;
  float drag_x;
  float drag_y;
  const char *prefetch_paths[PREFETCH_SLOT_COUNT];
  bool sdl_initialized;
  bool running;
} Viewer;

static void print_usage(const char *program);
static bool init_viewer(Viewer *viewer, const char *path);
static bool init_sdl(Viewer *viewer, const char *title);
static bool load_image(const char *path, Image *image);
static bool take_prefetched_image(Prefetcher *prefetcher, const char *path, Image *image);
static bool create_texture_from_image(SDL_Renderer *renderer, const Image *image, SDL_Texture **texture);
static void reset_orientation(Viewer *viewer);
static void update_oriented_dimensions(Viewer *viewer);
static void rotate_image_clockwise(Viewer *viewer);
static void rotate_image_counterclockwise(Viewer *viewer);
static void flip_image_horizontal(Viewer *viewer);
static void flip_image_vertical(Viewer *viewer);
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

  yazi_notify_exit(navigator_current(&viewer.navigator));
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
  viewer->texture_width = image.width;
  viewer->texture_height = image.height;
  reset_orientation(viewer);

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

static void reset_orientation(Viewer *viewer) {
  viewer->rvx = 1;
  viewer->rvy = 0;
  viewer->dvx = 0;
  viewer->dvy = 1;
  viewer->image_width = viewer->texture_width;
  viewer->image_height = viewer->texture_height;
}

static void update_oriented_dimensions(Viewer *viewer) {
  viewer->image_width = abs(viewer->rvx) * viewer->texture_width + abs(viewer->dvx) * viewer->texture_height;
  viewer->image_height = abs(viewer->rvy) * viewer->texture_width + abs(viewer->dvy) * viewer->texture_height;
  viewer->view_center_x = (float)viewer->image_width / 2.0f;
  viewer->view_center_y = (float)viewer->image_height / 2.0f;
  viewer->dragging = false;
  clamp_view(viewer);
}

static void rotate_image_clockwise(Viewer *viewer) {
  const int old_rvx = viewer->rvx;
  const int old_rvy = viewer->rvy;
  const int old_dvx = viewer->dvx;
  const int old_dvy = viewer->dvy;
  viewer->rvx = -old_rvy;
  viewer->rvy = old_rvx;
  viewer->dvx = -old_dvy;
  viewer->dvy = old_dvx;
  update_oriented_dimensions(viewer);
}

static void rotate_image_counterclockwise(Viewer *viewer) {
  const int old_rvx = viewer->rvx;
  const int old_rvy = viewer->rvy;
  const int old_dvx = viewer->dvx;
  const int old_dvy = viewer->dvy;
  viewer->rvx = old_rvy;
  viewer->rvy = -old_rvx;
  viewer->dvx = old_dvy;
  viewer->dvy = -old_dvx;
  update_oriented_dimensions(viewer);
}

static void flip_image_horizontal(Viewer *viewer) {
  viewer->rvx = -viewer->rvx;
  viewer->dvx = -viewer->dvx;
  update_oriented_dimensions(viewer);
}

static void flip_image_vertical(Viewer *viewer) {
  viewer->rvy = -viewer->rvy;
  viewer->dvy = -viewer->dvy;
  update_oriented_dimensions(viewer);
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
  case SDLK_KP_PLUS:
  case SDLK_RIGHTBRACKET: zoom_center(viewer, ZOOM_STEP); break;
  case SDLK_KP_MINUS:
  case SDLK_LEFTBRACKET: zoom_center(viewer, 1.0f / ZOOM_STEP); break;
  case SDLK_H: rotate_image_counterclockwise(viewer); break;
  case SDLK_L: rotate_image_clockwise(viewer); break;
  case SDLK_MINUS: flip_image_vertical(viewer); break;
  case SDLK_BACKSLASH: flip_image_horizontal(viewer); break;
  case SDLK_BACKSPACE:
  case SDLK_SLASH:
  case SDLK_0:
  case SDLK_KP_0:
  case SDLK_PERIOD: reset_view(viewer); break;
  case SDLK_J:
  case SDLK_N: switch_image(viewer, 1); break;
  case SDLK_K:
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
    viewer->texture_width = image.width;
    viewer->texture_height = image.height;
    reset_orientation(viewer);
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
  static const int offsets[PREFETCH_SLOT_COUNT] = {-1, 1, 2, 3, 4, 5};
  const char *desired[PREFETCH_SLOT_COUNT] = {};
  size_t desired_count = 0;
  const char *current = navigator_current(&viewer->navigator);

  for (size_t i = 0; i < PREFETCH_SLOT_COUNT; ++i) {
    if (viewer->navigator.count <= 1) { break; }
    const char *path = navigator_peek(&viewer->navigator, offsets[i]);
    if (path == nullptr || (current != nullptr && strcmp(path, current) == 0)) { continue; }
    bool duplicate = false;
    for (size_t j = 0; j < desired_count; ++j) {
      if (strcmp(path, desired[j]) == 0) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) { desired[desired_count++] = path; }
  }

  bool desired_used[PREFETCH_SLOT_COUNT] = {};
  bool slot_kept[PREFETCH_SLOT_COUNT] = {};
  for (size_t slot = 0; slot < PREFETCH_SLOT_COUNT; ++slot) {
    if (viewer->prefetch_paths[slot] == nullptr) { continue; }
    for (size_t i = 0; i < desired_count; ++i) {
      if (!desired_used[i] && strcmp(viewer->prefetch_paths[slot], desired[i]) == 0) {
        desired_used[i] = true;
        slot_kept[slot] = true;
        break;
      }
    }
  }

  size_t next_desired = 0;
  for (size_t slot = 0; slot < PREFETCH_SLOT_COUNT; ++slot) {
    if (slot_kept[slot]) { continue; }
    while (next_desired < desired_count && desired_used[next_desired]) { next_desired++; }
    const char *path = nullptr;
    if (next_desired < desired_count) {
      path = desired[next_desired];
      desired_used[next_desired] = true;
      next_desired++;
    }
    if (path != nullptr || viewer->prefetch_paths[slot] != nullptr) { request_prefetch(viewer->prefetcher, slot, path); }
    viewer->prefetch_paths[slot] = path;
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

  SDL_SetRenderDrawColor(viewer->renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
  SDL_RenderClear(viewer->renderer);

  if (viewer->rvx == 1 && viewer->rvy == 0 && viewer->dvx == 0 && viewer->dvy == 1) {
    const SDL_FRect dest = {
        .x = offset_x,
        .y = offset_y,
        .w = (float)viewer->image_width * scale,
        .h = (float)viewer->image_height * scale,
    };
    SDL_RenderTexture(viewer->renderer, viewer->texture, nullptr, &dest);
  } else {
    const float texture_width = (float)viewer->texture_width;
    const float texture_height = (float)viewer->texture_height;
    const float min_x = (viewer->rvx < 0 ? texture_width * (float)viewer->rvx : 0.0f) +
                        (viewer->dvx < 0 ? texture_height * (float)viewer->dvx : 0.0f);
    const float min_y = (viewer->rvy < 0 ? texture_width * (float)viewer->rvy : 0.0f) +
                        (viewer->dvy < 0 ? texture_height * (float)viewer->dvy : 0.0f);

    const SDL_FPoint origin = {
        .x = offset_x - min_x * scale,
        .y = offset_y - min_y * scale,
    };
    const SDL_FPoint right = {
        .x = offset_x + (texture_width * (float)viewer->rvx - min_x) * scale,
        .y = offset_y + (texture_width * (float)viewer->rvy - min_y) * scale,
    };
    const SDL_FPoint down = {
        .x = offset_x + (texture_height * (float)viewer->dvx - min_x) * scale,
        .y = offset_y + (texture_height * (float)viewer->dvy - min_y) * scale,
    };
    SDL_RenderTextureAffine(viewer->renderer, viewer->texture, nullptr, &origin, &right, &down);
  }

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
