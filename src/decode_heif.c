#include "decoders.h"

#include <stdlib.h>
#include <string.h>

#if defined(HAVE_LIBHEIF)
#include <libheif/heif.h>

ImageLoadResult image_decode_heif(const char *path) {
  ImageLoadResult result = {};

  heif_context *context = heif_context_alloc();
  if (context == nullptr) {
    result.error = bigeye_error_create("failed to create HEIF decoder");
    return result;
  }

  heif_error error = heif_context_read_from_file(context, path, nullptr);
  if (error.code != heif_error_Ok) {
    result.error = bigeye_error_create(error.message);
    heif_context_free(context);
    return result;
  }

  heif_image_handle *handle = nullptr;
  error = heif_context_get_primary_image_handle(context, &handle);
  if (error.code != heif_error_Ok || handle == nullptr) {
    result.error = bigeye_error_create(error.message);
    heif_context_free(context);
    return result;
  }

  heif_image *image = nullptr;
  error = heif_decode_image(handle, &image, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, nullptr);
  if (error.code != heif_error_Ok || image == nullptr) {
    result.error = bigeye_error_create(error.message);
    heif_image_handle_release(handle);
    heif_context_free(context);
    return result;
  }

  int stride = 0;
  const uint8_t *plane = heif_image_get_plane_readonly(image, heif_channel_interleaved, &stride);
  const int width = heif_image_get_primary_width(image);
  const int height = heif_image_get_primary_height(image);
  if (plane == nullptr || stride <= 0 || width <= 0 || height <= 0 || width > 65536 || height > 65536 ||
      (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    result.error = bigeye_error_create("invalid HEIF image data");
    heif_image_release(image);
    heif_image_handle_release(handle);
    heif_context_free(context);
    return result;
  }

  const size_t row_bytes = (size_t)width * 4;
  const size_t pixel_count = row_bytes * (size_t)height;
  uint8_t *pixels = malloc(pixel_count);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    heif_image_release(image);
    heif_image_handle_release(handle);
    heif_context_free(context);
    return result;
  }
  for (int y = 0; y < height; ++y) { memcpy(pixels + (size_t)y * row_bytes, plane + (size_t)y * (size_t)stride, row_bytes); }

  heif_image_release(image);
  heif_image_handle_release(handle);
  heif_context_free(context);

  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
#elif defined(HAVE_LIBAV)
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libswscale/swscale.h>

ImageLoadResult image_decode_heif(const char *path) {
  ImageLoadResult result = {};
  av_log_set_level(AV_LOG_ERROR);

  AVFormatContext *format = nullptr;
  if (avformat_open_input(&format, path, nullptr, nullptr) < 0) {
    result.error = bigeye_error_create("failed to open HEIF image");
    return result;
  }
  if (avformat_find_stream_info(format, nullptr) < 0) {
    result.error = bigeye_error_create("failed to read HEIF stream info");
    avformat_close_input(&format);
    return result;
  }

  const int stream_index = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  if (stream_index < 0) {
    result.error = bigeye_error_create("HEIF image has no video stream");
    avformat_close_input(&format);
    return result;
  }

  AVStream *stream = format->streams[stream_index];
  const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
  if (codec == nullptr) {
    result.error = bigeye_error_create("HEIF codec is not supported");
    avformat_close_input(&format);
    return result;
  }

  AVCodecContext *decoder = avcodec_alloc_context3(codec);
  if (decoder == nullptr || avcodec_parameters_to_context(decoder, stream->codecpar) < 0 ||
      avcodec_open2(decoder, codec, nullptr) < 0) {
    result.error = bigeye_error_create("failed to initialize HEIF decoder");
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    return result;
  }

  AVPacket *packet = av_packet_alloc();
  AVFrame *frame = av_frame_alloc();
  bool decoded = false;
  if (packet != nullptr && frame != nullptr) {
    while (!decoded && av_read_frame(format, packet) >= 0) {
      if (packet->stream_index != stream_index) {
        av_packet_unref(packet);
        continue;
      }
      if (avcodec_send_packet(decoder, packet) == 0) {
        while (avcodec_receive_frame(decoder, frame) == 0) {
          decoded = true;
          break;
        }
      }
      av_packet_unref(packet);
    }
    if (!decoded && avcodec_send_packet(decoder, nullptr) == 0) {
      while (avcodec_receive_frame(decoder, frame) == 0) {
        decoded = true;
        break;
      }
    }
  }

  if (!decoded) {
    result.error = bigeye_error_create("failed to decode HEIF image");
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    return result;
  }

  const int width = frame->width;
  const int height = frame->height;
  if (width <= 0 || height <= 0 || width > 65536 || height > 65536 || (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    result.error = bigeye_error_create("invalid HEIF dimensions");
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    return result;
  }

  uint8_t *pixels = malloc((size_t)width * (size_t)height * 4);
  if (pixels == nullptr) {
    result.error = bigeye_error_create("out of memory");
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    return result;
  }

  struct SwsContext *scaler = sws_getContext(width, height, (enum AVPixelFormat)frame->format, width, height, AV_PIX_FMT_RGBA,
                                             SWS_BILINEAR, nullptr, nullptr, nullptr);
  if (scaler == nullptr) {
    result.error = bigeye_error_create("failed to initialize HEIF scaler");
    free(pixels);
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&format);
    return result;
  }

  uint8_t *destination[4] = {pixels, nullptr, nullptr, nullptr};
  int destination_linesize[4] = {width * 4, 0, 0, 0};
  sws_scale(scaler, (const uint8_t *const *)frame->data, frame->linesize, 0, height, destination, destination_linesize);
  sws_freeContext(scaler);

  av_frame_free(&frame);
  av_packet_free(&packet);
  avcodec_free_context(&decoder);
  avformat_close_input(&format);

  result.success = true;
  result.image.width = width;
  result.image.height = height;
  result.image.pixels = pixels;
  return result;
}
#else
ImageLoadResult image_decode_heif(const char *path) {
  (void)path;
  ImageLoadResult result = {};
  result.error = bigeye_error_create("HEIF support is not available");
  return result;
}
#endif
