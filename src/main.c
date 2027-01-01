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
  const int image_width = image.width;
  const int image_height = image.height;

  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    image_free(&image);
    return 1;
  }

  SDL_Window *window = SDL_CreateWindow("big-eye", 1, 1, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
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

  SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, image_width, image_height);
  if (texture == nullptr) {
    fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }

  if (!SDL_UpdateTexture(texture, nullptr, image.pixels, image_width * 4)) {
    fprintf(stderr, "SDL_UpdateTexture failed: %s\n", SDL_GetError());
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    image_free(&image);
    return 1;
  }
  image_free(&image);

  bool running = true;
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) {
        running = false;
      } else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_Q) {
        running = false;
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

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
