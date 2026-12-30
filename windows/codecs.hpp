#pragma once
#include <libheif/heif.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <memory>
#include <vector>
#include <cstring>

namespace lp {
struct Rgba {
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
  WebPBitstreamFeatures info{};
  if (WebPGetFeatures(data.data(), data.size(), &info) != VP8_STATUS_OK ||
      !result.init(info.width, info.height))
    return false;
  if (!info.has_animation)
    return WebPDecodeRGBAInto(data.data(), data.size(), result.pixels.data(),
                              result.pixels.size(), info.width * 4) != nullptr;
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
  std::memcpy(result.pixels.data(), frame, result.pixels.size());
  return true;
}
inline bool heicFrame(const std::vector<uint8_t> &data, bool thumb,
                      Rgba &result) {
  using Context = std::unique_ptr<heif_context, decltype(&heif_context_free)>;
  using Handle =
      std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)>;
  using Picture = std::unique_ptr<heif_image, decltype(&heif_image_release)>;
  Context ctx(heif_context_alloc(), heif_context_free);
  if (!ctx)
    return false;
  heif_context_set_max_decoding_threads(ctx.get(), thumb ? 1 : 3);
  if (heif_context_read_from_memory_without_copy(ctx.get(), data.data(),
                                                 data.size(), nullptr)
          .code != heif_error_Ok)
    return false;
  heif_image_handle *primary = nullptr;
  if (heif_context_get_primary_image_handle(ctx.get(), &primary).code !=
          heif_error_Ok ||
      !primary)
    return false;
  Handle main(primary, heif_image_handle_release);
  auto decodeOne = [&](heif_image_handle *item) {
    if (!Rgba::bounded(heif_image_handle_get_width(item),
                       heif_image_handle_get_height(item)))
      return false;
    heif_image *raw = nullptr;
    if (heif_decode_image(item, &raw, heif_colorspace_RGB,
                          heif_chroma_interleaved_RGBA, nullptr)
                .code != heif_error_Ok ||
        !raw)
      return false;
    Picture picture(raw, heif_image_release);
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
                         Rgba &image) {
  auto ext = path.extension().u8string();
  for (char &c : ext)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  if (ext != ".webp" && ext != ".heic" && ext != ".heif" && ext != ".hif")
    return false;
  std::ifstream src(path, std::ios::binary | std::ios::ate);
  auto n = src.tellg();
  if (!src || n < 12 || n > 256 * 1024 * 1024)
    return false;
  std::vector<uint8_t> data(static_cast<size_t>(n));
  src.seekg(0);
  if (!src.read(reinterpret_cast<char *>(data.data()), n))
    return false;
  if (ext == ".webp")
    return webpFrame(data, image);
  return heicFrame(data, thumb, image);
}
} // namespace lp
