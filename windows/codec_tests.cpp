#include "codecs.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
  assert(argc >= 3);
  assert(heif_init(nullptr).code == heif_error_Ok);
  for (int i = 1; i < argc; i++) {
    lp::Rgba pic;
    for (bool thumb : {false, true}) {
      assert(lp::bundledFrame(argv[i], thumb, pic));
      assert(pic.pixels.size() == 4ull * pic.width * pic.height &&
             !pic.pixels.empty());
      if (i == 2)
        assert(pic.details.webpFrames == 1);
      if (i == 1)
        assert(pic.width == (thumb ? 320 : 1280) &&
               pic.height == (thumb ? 212 : 854));
      std::cout << argv[i] << " " << (thumb ? "thumb" : "full") << " "
                << pic.width << " x " << pic.height << "\n";
    }
  }
  lp::Rgba img;
  std::vector<uint8_t> bad(32, 0);
  assert(!lp::webpFrame(bad, img) && !lp::heicFrame(bad, false, img));
  assert(!lp::Rgba::bounded(70000, 5000));
  heif_deinit();
}
