#pragma once
#include "rotation.hpp"
#include <libheif/heif.h>
#include <libheif/heif_sequences.h>
#include <webp/demux.h>
#include <fstream>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <cmath>

namespace lp {
using Bytes = std::vector<uint8_t>;
using Send = std::function<bool(Image, int)>;
inline Bytes readPicture(const std::filesystem::path &path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  auto size = in.tellg();
  if (!in || size < 12 || size > 256 * 1024 * 1024)
    return {};
  Bytes data(static_cast<size_t>(size));
  in.seekg(0);
  if (!in.read(reinterpret_cast<char *>(data.data()), size))
    return {};
  return data;
}
inline uint32_t be32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | p[3];
}
struct Clip {
  size_t start = 0, len = 0, stillBytes = 0;
};
inline Clip embeddedMovie(const Bytes &data) {
  // Android HEIF Motion Photos wrap an independent ISO BMFF movie in mpvd.
  // Some exporters directly append a second ftyp box after the still.
  auto startsMovie = [&](size_t o, size_t n) {
    return n >= 16 && be32(&data[o]) >= 16 && be32(&data[o]) <= n &&
           !std::memcmp(data.data() + o + 4, "ftyp", 4);
  };
  if (!startsMovie(0, data.size()))
    return {};
  size_t o = 0;
  for (unsigned boxes = 0; boxes < 65536 && data.size() - o >= 8; boxes++) {
    auto p = data.data() + o;
    uint64_t size = be32(p);
    size_t header = 8;
    if (size == 1) {
      if (data.size() - o < 16)
        return {};
      size = (uint64_t(be32(p + 8)) << 32) | be32(p + 12);
      header = 16;
    } else if (!size)
      size = data.size() - o;
    if (size < header || size > data.size() - o)
      return {};
    if (!std::memcmp(p + 4, "mpvd", 4) &&
        startsMovie(o + header, size - header))
      return {o + header, size - header, o};
    if (o && startsMovie(o, data.size() - o))
      return {o, data.size() - o, o};
    o += size;
  }
  return {};
}
using TrackPtr = std::unique_ptr<heif_track, decltype(&heif_track_release)>;
inline TrackPtr visualTrack(heif_context *ctx) {
  return TrackPtr(
      heif_context_has_sequence(ctx) ? heif_context_get_track(ctx, 0) : nullptr,
      heif_track_release);
}
inline bool frameSize(int w, int h) {
  return w > 0 && h > 0 && w <= 16384 && h <= 16384 &&
         uint64_t(w) * h <= 32000000;
}
inline Image bgraFrame(const uint8_t *src, size_t stride, int w, int h) {
  if (!src || !frameSize(w, h) || stride < 4u * unsigned(w))
    return {};
  auto pic = std::make_shared<DIB>();
  pic->w = pic->sourceWidth = w;
  pic->h = pic->sourceHeight = h;
  pic->data.resize(size_t(w) * h * 4);
  for (int y = 0; y < h; y++) {
    auto dst = pic->data.data() + size_t(y) * w * 4;
    auto row = src + stride * y;
    for (int x = 0; x < w; x++, row += 4, dst += 4) {
      int a = row[3], base = (((x / 16) ^ (y / 16)) & 1) ? 96 : 128;
      for (int c = 0; c < 3; c++)
        dst[c] = a == 255 ? row[2 - c]
                          : (row[2 - c] * a + base * (255 - a) + 127) / 255;
      dst[3] = 255;
    }
  }
  return pic;
}
inline bool readSequence(heif_context *ctx, const Send &send) {
  auto track = visualTrack(ctx);
  if (!track)
    return false;
  uint16_t w = 0, h = 0;
  if (heif_track_get_image_resolution(track.get(), &w, &h).code !=
          heif_error_Ok ||
      !frameSize(w, h))
    return false;
  uint32_t hz = heif_track_get_timescale(track.get());
  std::unique_ptr<heif_decoding_options, decltype(&heif_decoding_options_free)>
      opt(heif_decoding_options_alloc(), heif_decoding_options_free);
  if (!opt)
    return false;
  opt->ignore_sequence_editlist = 1;
  for (unsigned n = 0; n < 60000; n++) {
    heif_image *raw = nullptr;
    auto status =
        heif_track_decode_next_image(track.get(), &raw, heif_colorspace_RGB,
                                     heif_chroma_interleaved_RGBA, opt.get());
    std::unique_ptr<heif_image, decltype(&heif_image_release)> image(
        raw, heif_image_release);
    if (status.code == heif_error_End_of_sequence)
      return n > 0;
    if (status.code != heif_error_Ok || !raw)
      return false;
    int fw = heif_image_get_width(raw, heif_channel_interleaved),
        fh = heif_image_get_height(raw, heif_channel_interleaved);
    size_t stride = 0;
    auto plane =
        heif_image_get_plane_readonly2(raw, heif_channel_interleaved, &stride);
    auto frame = bgraFrame(plane, stride, fw, fh);
    if (!frame)
      return false;
    uint32_t ticks = heif_image_get_duration(raw);
    int ms = hz && ticks
                 ? int(std::clamp<uint64_t>(
                       (uint64_t(ticks) * 1000 + hz / 2) / hz, 10, 60000))
                 : 100;
    if (!send(std::move(frame), ms))
      return true;
  }
  return true;
}
inline bool heicMovie(const Bytes &bytes, const Send &send) {
  std::unique_ptr<heif_context, decltype(&heif_context_free)> ctx(
      heif_context_alloc(), heif_context_free);
  if (!ctx || bytes.empty())
    return false;
  heif_context_set_max_decoding_threads(ctx.get(), 3);
  auto clip = embeddedMovie(bytes);
  if (heif_context_read_from_memory_without_copy(
          ctx.get(), bytes.data(), clip.len ? clip.stillBytes : bytes.size(),
          nullptr)
          .code != heif_error_Ok)
    return false;
  return readSequence(ctx.get(), send);
}
inline bool webpMovie(const Bytes &bytes, const Send &send) {
  WebPData data{bytes.data(), bytes.size()};
  std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> decoder(
      WebPAnimDecoderNew(&data, nullptr), WebPAnimDecoderDelete);
  WebPAnimInfo info{};
  if (!decoder || !WebPAnimDecoderGetInfo(decoder.get(), &info) ||
      !frameSize(info.canvas_width, info.canvas_height) || info.frame_count < 2)
    return false;
  int last = 0;
  while (WebPAnimDecoderHasMoreFrames(decoder.get())) {
    int timestamp = 0;
    uint8_t *pixels = nullptr;
    if (!WebPAnimDecoderGetNext(decoder.get(), &pixels, &timestamp))
      return false;
    auto image = bgraFrame(pixels, info.canvas_width * 4, info.canvas_width,
                           info.canvas_height);
    if (!image)
      return false;
    int ms = int(std::clamp<int64_t>(int64_t(timestamp) - last, 10, 60000));
    if (!send(std::move(image), ms))
      break;
    last = timestamp;
  }
  return true;
}
} // namespace lp
