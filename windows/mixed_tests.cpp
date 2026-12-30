#include "queue.hpp"
#include "codecs.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
using namespace lp;
int main(int argc, char **argv) {
  assert(argc == 4);
  heif_init(nullptr);
  LoadQueue q(4 << 20);
  std::condition_variable cv;
  std::mutex g;
  auto decode = [&](const Request &r) {
    Rgba img;
    if (!bundledFrame(r.file, r.key.level == 0, img))
      return Image{};
    auto out =
        bgraFrame(img.pixels.data(), 4 * img.width, img.width, img.height);
    out->movie = img.movie;
    return out;
  };
  auto worker = [&](bool small) {
    q.run(small, decode, [&](Key) {
      std::lock_guard<std::mutex> l(g);
      cv.notify_all();
    });
  };
  std::thread a(worker, false), b(worker, false), c(worker, true);
  q.clear(1);
  for (int i = 0; i < 500; i++) {
    auto req = [&](int n, int l) {
      return Request{{1, n, l, n % 4}, argv[1 + n % 3]};
    };
    q.plan({req(i, 1), req(i + 1, 1), req(i + 2, 1), req(i, 0), req(i + 1, 0),
            req(i + 2, 0)});
    std::unique_lock<std::mutex> lock(g);
    Image pic;
    bool ready = cv.wait_for(lock, std::chrono::seconds(4), [&] {
      bool known;
      pic = q.get(req(i, 1).key, &known);
      return known;
    });
    assert(ready && pic &&
           pic->movie == (i % 3 == 0   ? MovieKind::Sequence
                          : i % 3 == 1 ? MovieKind::Still
                                       : MovieKind::WebP));
  }
  q.shutdown();
  a.join();
  b.join();
  c.join();
  heif_deinit();
  std::cout
      << "500 mixed full images (repeated sources) and thumbnails, PASS\n";
}
