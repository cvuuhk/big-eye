#pragma once

#include "image.h"

ImageLoadResult image_decode_png(const char *path);
ImageLoadResult image_decode_jpeg(const char *path);
ImageLoadResult image_decode_jpeg_xl(const char *path);
ImageLoadResult image_decode_jpeg_2000(const char *path);
ImageLoadResult image_decode_tiff(const char *path);
ImageLoadResult image_decode_webp(const char *path);
ImageLoadResult image_decode_gif(const char *path);
ImageLoadResult image_decode_bmp(const char *path);
ImageLoadResult image_decode_tga(const char *path);
ImageLoadResult image_decode_heif(const char *path);
ImageLoadResult image_decode_avif(const char *path);
ImageLoadResult image_decode_svg(const char *path);
