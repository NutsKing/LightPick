#include "jpeg.hpp"
#include <cassert>
#include <iostream>
using namespace lp;
int main() {
  std::vector<uint8_t> rgb(320 * 200 * 3, 0);
  for (int y = 0; y < 200; y++)
    for (int x = 0; x < 320; x++) {
      rgb[(320 * y + x) * 3] = (x < 160) ? 255 : 0;
      rgb[(320 * y + x) * 3 + 2] = (y < 100) ? 255 : 0;
    }
  auto c = tj3Init(TJINIT_COMPRESS);
  assert(c && !tj3Set(c, TJPARAM_QUALITY, 90) &&
         !tj3Set(c, TJPARAM_SUBSAMP, TJSAMP_420));
  for (int progressive : {0, 1}) {
    assert(!tj3Set(c, TJPARAM_PROGRESSIVE, progressive));
    unsigned char *data = nullptr;
    size_t len = 0;
    assert(!tj3Compress8(c, rgb.data(), 320, 0, 200, TJPF_RGB, &data, &len));
    std::vector<uint8_t> jpg(data, data + len);
    tj3Free(data);
    assert(!jpegDecode({}, 1));
    assert(!jpegDecode({255, 216, 255, 225, 0, 0}, 1));
    auto thumb = jpegDecode(jpg, 0);
    assert(thumb && thumb->w <= 180 && thumb->h <= 180);
    for (int n = 1; n <= 8; n++) {
      std::vector<uint8_t> tag = {
          255, 225, 0, 34, 'E',        'x', 'i', 'f', 0,  0, 'I', 'I',
          42,  0,   8, 0,  0,          0,   1,   0,   18, 1, 3,   0,
          1,   0,   0, 0,  uint8_t(n), 0,   0,   0,   0,  0, 0,   0};
      auto copy = jpg;
      copy.insert(copy.begin() + 2, tag.begin(), tag.end());
      assert(jpegOrientation(copy) == n);
      auto im = jpegDecode(copy, 1);
      assert(im && im->details.jpegTurbo &&
             im->sourceWidth == (n >= 5 ? 200 : 320));
      int expected[] = {0, 3, 1, 0, 2, 3, 2, 0, 1};
      assert((im->data[0] > 200) + 2 * (im->data[2] > 200) == expected[n] &&
             im->data[3] == 255);
      for (size_t end = 0; end < 40; end++)
        jpegOrientation({copy.begin(), copy.begin() + end});
    }
    for (int i = 0; i < 1000; i++)
      assert(jpegDecode(jpg, i % 3));
  }
  tj3Destroy(c);
  std::cout << "PASS 2000 baseline/progressive JPEG decodes, EXIF 1-8, BGRA, "
               "truncations, thumbnail and zoom\n";
}
