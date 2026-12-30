#pragma once
#include "queue.hpp"
#include <turbojpeg.h>
namespace lp {
// Read only IFD0 Orientation. Offsets must stay within the APP1 segment.
inline int jpegOrientation(const std::vector<uint8_t> &b) {
  if (b.size() < 4 || b[0] != 255 || b[1] != 216)
    return 1;
  size_t pos = 2;
  while (pos < b.size() && b[pos] == 255) {
    while (pos < b.size() && b[pos] == 255)
      ++pos;
    if (pos >= b.size())
      break;
    int marker = b[pos++];
    if (marker == 218 || marker == 217 || pos + 2 > b.size())
      break;
    if (marker == 1 || (marker >= 208 && marker <= 215))
      continue;
    size_t len = 256 * b[pos] + b[pos + 1];
    if (len < 2 || len > b.size() - pos)
      break;
    auto p = b.data() + pos;
    pos += len;
    if (marker != 225 || len < 18 || memcmp(p + 2, "Exif\0\0", 6))
      continue;
    p += 8;
    len -= 8;
    bool le = p[0] == 'I';
    if ((!le && p[0] != 'M') || p[0] != p[1])
      continue;
    auto word = [&](size_t i) -> unsigned {
      return le ? p[i] + 256 * p[i + 1] : p[i] * 256 + p[i + 1];
    };
    auto full = [&](size_t i) -> unsigned {
      return le ? word(i) + (word(i + 2) << 16) : (word(i) << 16) + word(i + 2);
    };
    if (word(2) != 42)
      continue;
    size_t offset = full(4);
    if (offset < 8 || offset > len - 2)
      continue;
    unsigned count = word(offset);
    offset += 2;
    for (unsigned k = 0; k < count && offset + 12 <= len; k++, offset += 12) {
      if (word(offset) == 274 && word(offset + 2) == 3 &&
          full(offset + 4) == 1) {
        int v = word(offset + 8);
        if (v >= 1 && v <= 8)
          return v;
      }
    }
  }
  return 1;
}
inline Image jpegDecode(const std::vector<uint8_t> &b, int level) {
  if (b.size() < 4 || b[0] != 255 || b[1] != 216)
    return {};
  std::unique_ptr<void, decltype(&tj3Destroy)> handle(
      tj3Init(TJINIT_DECOMPRESS), &tj3Destroy);
  auto tj = handle.get();
  if (!tj || tj3Set(tj, TJPARAM_MAXPIXELS, 350000000) ||
      tj3Set(tj, TJPARAM_MAXMEMORY, 192) ||
      tj3Set(tj, TJPARAM_SCANLIMIT, 256) ||
      tj3DecompressHeader(tj, b.data(), b.size()))
    return {};
  int w = tj3Get(tj, TJPARAM_JPEGWIDTH), h = tj3Get(tj, TJPARAM_JPEGHEIGHT);
  int space = tj3Get(tj, TJPARAM_COLORSPACE);
  if (w <= 0 || h <= 0 || space == TJCS_CMYK || space == TJCS_YCCK ||
      tj3Get(tj, TJPARAM_PRECISION) != 8)
    return {};
  int count = 0, limit = level == 0 ? 180 : level == 1 ? 3000 : 16000;
  auto factors = tj3GetScalingFactors(&count);
  tjscalingfactor best{0, 1};
  // Choose the largest native IDCT size within the preview budget.
  for (int i = 0; i < count; i++) {
    auto f = factors[i];
    if (f.num > f.denom || f.num * best.denom <= best.num * f.denom)
      continue;
    int x = TJSCALED(w, f), y = TJSCALED(h, f);
    if (uint64_t(x) * y > 48000000 ||
        (std::max(x, y) > limit && !(level == 0 && f.num * 8 == f.denom)))
      continue;
    best = f;
  }
  if (!best.num || tj3SetScalingFactor(tj, best))
    return {};
  auto pic = std::make_shared<DIB>();
  pic->details.jpegTurbo = true;
  pic->sourceWidth = w;
  pic->sourceHeight = h;
  pic->w = TJSCALED(w, best);
  pic->h = TJSCALED(h, best);
  pic->data.resize(size_t(pic->w) * pic->h * 4);
  if (tj3Decompress8(tj, b.data(), b.size(), pic->data.data(), 0, TJPF_BGRA))
    return {};
  if (!level && std::max(pic->w, pic->h) > 180)
    pic = railPreview(pic);
  int exif = jpegOrientation(b);
  static constexpr int quarter[] = {0, 0, 0, 2, 2, 1, 1, 3, 3};
  pic = rotated(pic, quarter[exif]);
  if (pic && (exif == 2 || exif == 4 || exif == 5 || exif == 7)) {
    for (int y = 0; y < pic->h; y++) {
      auto row = pic->data.data() + size_t(y) * pic->w * 4;
      for (int x = 0; x < pic->w / 2; x++)
        std::swap_ranges(row + 4 * x, row + 4 * x + 4,
                         row + 4 * (pic->w - 1 - x));
    }
  }
  return pic;
}
} // namespace lp
