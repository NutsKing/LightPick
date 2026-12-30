#pragma once
#include "movie.hpp"
#include <libheif/heif.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <memory>
#include <vector>
#include <cstring>
#include <atomic>

namespace lp {
struct Rgba {
  MediaDetails details;
  MovieKind movie = MovieKind::Still;
  int width = 0, height = 0;
  std::vector<uint8_t> pixels;
  static bool bounded(int w, int h) {
    return w > 0 && h > 0 && w <= 60000 && h <= 60000 &&
           uint64_t(w) * h <= 80000000;
  }
  bool init(int w, int h) {
    if (!bounded(w, h))
      return false;
    width = w;
    height = h;
    pixels.resize(size_t(w) * h * 4);
    return true;
  }
};

inline bool webpFrame(const std::vector<uint8_t> &data, Rgba &result) {
  result.details = {};
  result.movie = MovieKind::Still;
  WebPBitstreamFeatures info{};
  if (WebPGetFeatures(data.data(), data.size(), &info) != VP8_STATUS_OK ||
      !result.init(info.width, info.height))
    return false;
  if (!info.has_animation) {
    bool ok =
        WebPDecodeRGBAInto(data.data(), data.size(), result.pixels.data(),
                           result.pixels.size(), info.width * 4) != nullptr;
    if (ok)
      result.details.webpFrames = 1;
    return ok;
  }
  result.movie = MovieKind::WebP;
  WebPData bytes{data.data(), data.size()};
  using Anim =
      std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)>;
  Anim dec(WebPAnimDecoderNew(&bytes, nullptr), WebPAnimDecoderDelete);
  WebPAnimInfo meta{};
  int timestamp = 0;
  uint8_t *frame = nullptr;
  if (!dec || !WebPAnimDecoderGetInfo(dec.get(), &meta) ||
      meta.canvas_width != unsigned(info.width) ||
      meta.canvas_height != unsigned(info.height) ||
      !WebPAnimDecoderGetNext(dec.get(), &frame, &timestamp) || !frame)
    return false;
  result.details.webpFrames = meta.frame_count;
  if (meta.frame_count < 2)
    result.movie = MovieKind::Still;
  std::memcpy(result.pixels.data(), frame, result.pixels.size());
  return true;
}
inline bool heicFrame(const std::vector<uint8_t> &data, bool thumb,
                      Rgba &result, std::atomic_bool *cancel = nullptr) {
  using Context = std::unique_ptr<heif_context, decltype(&heif_context_free)>;
  using Handle =
      std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)>;
  using Picture = std::unique_ptr<heif_image, decltype(&heif_image_release)>;
  Context ctx(heif_context_alloc(), heif_context_free);
  if (!ctx)
    return false;
  heif_context_set_max_decoding_threads(ctx.get(), thumb ? 1 : 3);
  result.details = {};
  auto clip = embeddedMovie(data);
  result.movie = clip.len ? MovieKind::Embedded : MovieKind::Still;
  // A second ftyp may make the HEIF parser reject the entire container.
  size_t end = clip.len ? clip.stillBytes : data.size();
  if (heif_context_read_from_memory_without_copy(ctx.get(), data.data(), end,
                                                 nullptr)
          .code != heif_error_Ok)
    return false;
  result.details.heif = true;
  if (visualTrack(ctx.get()))
    result.movie = MovieKind::Sequence;

  heif_image_handle *primary = nullptr;
  if (heif_context_get_primary_image_handle(ctx.get(), &primary).code !=
          heif_error_Ok ||
      !primary) {
    if (result.movie != MovieKind::Sequence)
      return false;
    bool got = false;
    readSequence(ctx.get(), [&](Image frame, int) {
      result.width = frame->w;
      result.height = frame->h;
      result.pixels = std::move(frame->data);
      for (size_t n = 0; n < result.pixels.size(); n += 4)
        std::swap(result.pixels[n], result.pixels[n + 2]);
      got = true;
      return false;
    });
    return got;
  }
  Handle main(primary, heif_image_handle_release);
  std::unique_ptr<heif_decoding_options, decltype(&heif_decoding_options_free)>
      opt(heif_decoding_options_alloc(), heif_decoding_options_free);
  if (!opt)
    return false;
  if (cancel) {
    opt->progress_user_data = cancel;
    opt->cancel_decoding = [](void *state) -> int {
      return static_cast<std::atomic_bool *>(state)->load() ? 1 : 0;
    };
  }
  auto decodeOne = [&](heif_image_handle *item) {
    if (cancel && cancel->load())
      return false;
    if (!Rgba::bounded(heif_image_handle_get_width(item),
                       heif_image_handle_get_height(item)))
      return false;
    heif_image *raw = nullptr;
    if (heif_decode_image(item, &raw, heif_colorspace_RGB,
                          heif_chroma_interleaved_RGBA, opt.get())
                .code != heif_error_Ok ||
        !raw)
      return false;
    Picture picture(raw, heif_image_release);
    if (cancel && cancel->load())
      return false;
    size_t stride = 0;
    auto plane =
        heif_image_get_plane_readonly2(raw, heif_channel_interleaved, &stride);
    int w = heif_image_get_width(raw, heif_channel_interleaved),
        h = heif_image_get_height(raw, heif_channel_interleaved);
    if (!plane || !result.init(w, h) || stride < size_t(w) * 4)
      return false;
    for (int y = 0; y < h; y++)
      std::memcpy(result.pixels.data() + size_t(y) * w * 4,
                  plane + size_t(y) * stride, size_t(w) * 4);
    return true;
  };
  if (thumb) {
    heif_item_id id{};
    heif_image_handle *small = nullptr;
    if (heif_image_handle_get_list_of_thumbnail_IDs(primary, &id, 1) == 1 &&
        heif_image_handle_get_thumbnail(primary, id, &small).code ==
            heif_error_Ok &&
        small) {
      Handle miniature(small, heif_image_handle_release);
      if (decodeOne(small))
        return true;
    }
  }
  return decodeOne(primary);
}
inline bool bundledFrame(const std::filesystem::path &path, bool thumb,
                         Rgba &image, std::atomic_bool *cancel = nullptr) {
  auto ext = path.extension().u8string();
  for (char &c : ext)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  if (ext != ".webp" && ext != ".heic" && ext != ".heif" && ext != ".hif" &&
      ext != ".heics" && ext != ".heifs")
    return false;
  auto data = readPicture(path);
  if (data.empty() || (cancel && cancel->load()))
    return false;
  if (ext == ".webp" ||
      (!memcmp(data.data(), "RIFF", 4) && !memcmp(data.data() + 8, "WEBP", 4)))
    return webpFrame(data, image);
  return heicFrame(data, thumb, image, cancel);
}
} // namespace lp
