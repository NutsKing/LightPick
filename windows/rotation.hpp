#pragma once
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>
#include <chrono>
#include <cstdint>
namespace lp {
enum class MovieKind { Still, Sequence, Embedded, WebP };
struct MediaDetails {
  bool heif = false;
  unsigned webpFrames = 0;
  bool jpegTurbo = false;
};
inline int64_t clockMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
struct DIB {
  int64_t started = 0, finished = 0;
  MediaDetails details;
  MovieKind movie = MovieKind::Still;
  int w = 0, h = 0, sourceWidth = 0, sourceHeight = 0;
  std::vector<unsigned char> data;
};
using Image = std::shared_ptr<DIB>;
// Convert straight RGBA to opaque Windows BGRX in-place.
inline void displayPixels(DIB &pic) {
  for (int y = 0; y < pic.h; ++y) {
    auto p = pic.data.data() + size_t(y) * pic.w * 4;
    for (int x = 0; x < pic.w; ++x, p += 4) {
      std::swap(p[0], p[2]);
      int a = p[3];
      if (a == 255)
        continue;
      int base = (((x / 16) ^ (y / 16)) & 1) ? 96 : 128;
      for (int c = 0; c < 3; ++c)
        p[c] = uint8_t((p[c] * a + 127) / 255 + (base * (255 - a) + 127) / 255);
      p[3] = 255;
    }
  }
}
// Operate on decoded, already EXIF-oriented pixels. Never modify a shared
// cache entry. Tile the transpose so the destination stays in cache.
inline Image rotated(const Image &input, int turns) {
  int q = (turns % 4 + 4) % 4;
  if (!input || !q)
    return input;
  int w = input->w, h = input->h;
  if (w <= 0 || h <= 0 || size_t(w) * h > 48000000 ||
      input->data.size() != size_t(w) * h * 4)
    return {};
  auto out = std::make_shared<DIB>();
  out->movie = input->movie;
  out->details = input->details;
  out->w = q % 2 ? h : w;
  out->h = q % 2 ? w : h;
  out->sourceWidth = q % 2 ? input->sourceHeight : input->sourceWidth;
  out->sourceHeight = q % 2 ? input->sourceWidth : input->sourceHeight;
  out->data.resize(input->data.size());
  for (int by = 0; by < h; by += 32)
    for (int bx = 0; bx < w; bx += 32)
      for (int y = by; y < std::min(by + 32, h); y++)
        for (int x = bx; x < std::min(bx + 32, w); x++) {
          size_t dst = q == 1   ? size_t(x) * h + h - 1 - y
                       : q == 2 ? size_t(h - 1 - y) * w + w - 1 - x
                                : size_t(w - 1 - x) * h + y;
          std::memcpy(&out->data[4 * dst],
                      &input->data[4 * (size_t(y) * w + x)], 4);
        }
  return out;
}
} // namespace lp
