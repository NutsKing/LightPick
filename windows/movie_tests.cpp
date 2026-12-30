#include "codecs.hpp"
#include "player.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace lp;
using namespace std::chrono_literals;
// Args: 8-frame HEVC sequence (5 fps), still HEIC, animated WebP and MP4.
int main(int argc, char **argv) {
  assert(argc == 5);
  assert(heif_init(nullptr).code == heif_error_Ok);
  {
    Rgba anim, still, web;
    assert(bundledFrame(argv[1], false, anim) &&
           anim.movie == MovieKind::Sequence);
    assert(bundledFrame(argv[2], false, still) &&
           still.movie == MovieKind::Still);
    assert(bundledFrame(argv[3], false, web) && web.movie == MovieKind::WebP);
    assert(anim.details.heif && still.details.heif &&
           web.details.webpFrames == 8);
    auto bytes = readPicture(argv[2]), mp4 = readPicture(argv[4]);
    assert(!embeddedMovie(bytes).len && mp4.size() > 24);
    size_t start = bytes.size();
    uint32_t n = uint32_t(mp4.size()) + 8;
    bytes.insert(bytes.end(),
                 {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8),
                  uint8_t(n), 'm', 'p', 'v', 'd'});
    bytes.insert(bytes.end(), mp4.begin(), mp4.end());
    Clip c = embeddedMovie(bytes);
    assert(c.start == start + 8 && c.len == mp4.size());
    Rgba combined;
    assert(heicFrame(bytes, false, combined) &&
           combined.movie == MovieKind::Embedded);
    bytes.erase(bytes.begin() + start, bytes.begin() + start + 8);
    assert(embeddedMovie(bytes).len == mp4.size());
    Rgba appended;
    assert(heicFrame(bytes, false, appended) &&
           appended.movie == MovieKind::Embedded);
    for (unsigned i = 0; i < 32; i++)
      assert(!embeddedMovie(Bytes(i, 0)).len);
    Player player;
    auto play = [&](int arg, MovieKind kind, int quarter) {
      player.start(argv[arg], kind, quarter);
      int count = 0;
      Bytes first;
      bool differs = false;
      auto end = std::chrono::steady_clock::now() + 10s;
      for (;;) {
        assert(std::chrono::steady_clock::now() < end);
        TimedPic frame;
        auto status = player.pop(frame);
        if (status == Player::Waiting) {
          std::this_thread::sleep_for(1ms);
          continue;
        }
        if (status == Player::End)
          break;
        assert(status == Player::Frame && frame.ms == 200 && frame.image);
        assert(frame.image->w == (quarter ? anim.height : anim.width));
        if (!count)
          first = frame.image->data;
        if (first != frame.image->data)
          differs = true;
        ++count;
        assert(count <= 8);
      }
      assert(count == 8 && differs);
    };
    play(1, MovieKind::Sequence, 0);
    play(1, MovieKind::Sequence, 1);
    player.start(argv[1], MovieKind::Sequence, 1);
    std::this_thread::sleep_for(50ms);
    player.cancel();
    TimedPic frame;
    assert(player.pop(frame) == Player::End);
    play(3, MovieKind::WebP, 0);
  }
  heif_deinit();
  std::cout << "PASS HEIC still and sequence, replay, rotation, cancel, WebP, "
               "embedded clip detection\n";
}
