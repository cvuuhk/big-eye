#include <SDL3/SDL.h>
#include <stdio.h>

int main(void)
{
  const int ver = SDL_GetVersion();
  printf(
      "big-eye (SDL %d.%d.%d)\n",
      SDL_VERSIONNUM_MAJOR(ver),
      SDL_VERSIONNUM_MINOR(ver),
      SDL_VERSIONNUM_MICRO(ver)
      );
  return 0;
}
