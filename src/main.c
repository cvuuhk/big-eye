#include "image.h"

#include <SDL3/SDL.h>
#include <stdio.h>

static void print_usage(const char *program) { fprintf(stderr, "usage: %s <image.png>\n", program); }

int main(int argc, char *argv[]) {
  if (argc != 2) {
    print_usage(argv[0]);
    return 2;
  }

  const char *path = argv[1];
  char error[256];
  Image image = {};
  if (!image_load(path, &image, error, sizeof(error))) {
    fprintf(stderr, "failed to load %s: %s\n", path, error);
    return 1;
  }

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    image_free(&image);
    return 1;
  }

  int max_width = image.width;
  int max_height = image.height;
  SDL_Rect bounds;
  if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &bounds)) {
    max_width = bounds.w;
    max_height = bounds.h;
  }

  float scale = 1.0f;
  if (image.width > max_width || image.height > max_height) {
    const float scale_x = (float)max_width / (float)image.width;
    const float scale_y = (float)max_height / (float)image.height;
    scale = scale_x < scale_y ? scale_x : scale_y;
  }

  int window_width = (int)((float)image.width * scale);
  int window_height = (int)((float)image.height * scale);
  if (window_width < 1) window_width = 1;
  if (window_height < 1) window_height = 1;

  SDL_Window *window = SDL_CreateWindow("big-eye", window_width, window_height, SDL_WINDOW_RESIZABLE);
  if (window == nullptr) {
    fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    SDL_Quit();
    image_free(&image);
    return 1;
  }
  SDL_SetWindowTitle(window, path);

  SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
  if (renderer == nullptr) {
    fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }

  SDL_Surface *surface = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32, image.pixels, image.width * 4);
  if (surface == nullptr) {
    fprintf(stderr, "SDL_CreateSurfaceFrom failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }

  SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
  SDL_DestroySurface(surface);
  if (texture == nullptr) {
    fprintf(stderr, "SDL_CreateTextureFromSurface failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }

  if (!SDL_SetRenderLogicalPresentation(renderer, image.width, image.height, SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
    fprintf(stderr, "SDL_SetRenderLogicalPresentation failed: %s\n", SDL_GetError());
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }

  bool running = true;
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) {
        running = false;
      } else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
        running = false;
      }
    }

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
  }

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  image_free(&image);
  return 0;
}
