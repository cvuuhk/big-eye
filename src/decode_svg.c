#include "decoders.h"

#include <cairo.h>
#include <librsvg/rsvg.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

ImageLoadResult image_decode_svg(const char *path) {
  ImageLoadResult result = {};

  GError *gerror = nullptr;
  RsvgHandle *handle = rsvg_handle_new_from_file(path, &gerror);
  if (handle == nullptr) {
    result.error =
        bigeye_error_create(gerror != nullptr && gerror->message != nullptr ? gerror->message : "failed to load SVG image");
    if (gerror != nullptr) { g_error_free(gerror); }
    return result;
  }

  rsvg_handle_set_dpi(handle, 96.0);
  double svg_width = 0.0;
  double svg_height = 0.0;
  if (!rsvg_handle_get_intrinsic_size_in_pixels(handle, &svg_width, &svg_height) || svg_width <= 0.0 || svg_height <= 0.0) {
    svg_width = 1000.0;
    svg_height = 1000.0;
  }

  const double max_dimension = svg_width > svg_height ? svg_width : svg_height;
  if (max_dimension > 2000.0) {
    const double scale = 2000.0 / max_dimension;
    svg_width *= scale;
    svg_height *= scale;
  }

  int width = (int)ceil(svg_width);
  int height = (int)ceil(svg_height);
  if (width < 1) { width = 1; }
  if (height < 1) { height = 1; }
  if (width > 8192 || height > 8192) {
    result.error = bigeye_error_create("SVG image too large");
    g_object_unref(handle);
    return result;
  }

  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
  if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    result.error = bigeye_error_create("failed to create SVG surface");
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return result;
  }

  cairo_t *cairo = cairo_create(surface);
  if (cairo_status(cairo) != CAIRO_STATUS_SUCCESS) {
    result.error = bigeye_error_create("failed to create SVG render context");
    cairo_destroy(cairo);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return result;
  }

  const RsvgRectangle viewport = {
      .x = 0.0,
      .y = 0.0,
      .width = (double)width,
      .height = (double)height,
  };
  if (!rsvg_handle_render_document(handle, cairo, &viewport, &gerror)) {
    result.error =
        bigeye_error_create(gerror != nullptr && gerror->message != nullptr ? gerror->message : "failed to render SVG image");
    if (gerror != nullptr) { g_error_free(gerror); }
    cairo_destroy(cairo);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return result;
  }

  cairo_surface_flush(surface);
  const size_t pixel_count = (size_t)width * (size_t)height;
  if (pixel_count > SIZE_MAX / 4) {
    result.error = bigeye_error_create("SVG image too large");
    cairo_destroy(cairo);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return result;
  }

  uint8_t *pixels = malloc(pixel_count * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    cairo_destroy(cairo);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    return result;
  }

  const uint8_t *source = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  for (int y = 0; y < height; ++y) {
    const uint8_t *row = source + (size_t)y * (size_t)stride;
    for (int x = 0; x < width; ++x) {
      const uint8_t b = row[x * 4 + 0];
      const uint8_t g = row[x * 4 + 1];
      const uint8_t r = row[x * 4 + 2];
      const uint8_t a = row[x * 4 + 3];
      const size_t offset = ((size_t)y * (size_t)width + (size_t)x) * 4;
      if (a == 0) {
        pixels[offset + 0] = 0;
        pixels[offset + 1] = 0;
        pixels[offset + 2] = 0;
        pixels[offset + 3] = 0;
      } else {
        pixels[offset + 0] = (uint8_t)(((unsigned)r * 255u) / a);
        pixels[offset + 1] = (uint8_t)(((unsigned)g * 255u) / a);
        pixels[offset + 2] = (uint8_t)(((unsigned)b * 255u) / a);
        pixels[offset + 3] = a;
      }
    }
  }

  cairo_destroy(cairo);
  cairo_surface_destroy(surface);
  g_object_unref(handle);

  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
