#include "queue.hpp"
#include <cassert>
#include <atomic>
#include <future>
#include <iostream>
using namespace lp;
using namespace std::chrono_literals;
void previewTests() {
  DIB d;
  d.w = 2;
  d.h = 1;
  d.data = {1, 2, 3, 255, 255, 0, 0, 0};
  displayPixels(d);
  assert((d.data == std::vector<uint8_t>{3, 2, 1, 255, 128, 128, 128, 255}));
  LoadQueue q;
  q.clear(1);
  std::promise<void> blocked, unlock, done;
  std::atomic_int calls{0};
  auto read = [&](const Request &r) -> Image {
    int call = ++calls;
    if (call == 1) {
      blocked.set_value();
      unlock.get_future().wait();
      assert(r.cancelled->load());
      return {};
    }
    assert(r.key.level == 1 && !r.cancelled->load());
    auto p = std::make_shared<DIB>();
    p->w = p->sourceWidth = 480;
    p->h = p->sourceHeight = 640;
    p->data.assign(size_t(p->w) * p->h * 4, 255);
    return p;
  };
  auto worker = [&](bool small) {
    q.run(small, read, [&](Key key) {
      if (key.level == 0)
        done.set_value();
    });
  };
  std::thread a(worker, false), b(worker, true);
  auto plan = [&]() {
    q.plan({{{1, 0, 1, 1}, "A.HEIC"}, {{1, 0, 0, 1}, "A.HEIC"}});
  };
  plan();
  assert(blocked.get_future().wait_for(2s) == std::future_status::ready);
  q.plan({});
  plan();
  unlock.set_value();
  assert(done.get_future().wait_for(3s) == std::future_status::ready);
  auto im = q.get({1, 0, 1, 1}), thumb = q.get({1, 0, 0, 1});
  assert(im && thumb && calls == 2);
  assert(im->w == 640 && im->h == 480 && im->finished >= im->started);
  assert(thumb->w == 180 && thumb->h == 135 && thumb->sourceWidth == 640);
  q.shutdown();
  a.join();
  b.join();
  std::cout << "PASS cancellation, revisit, rotated rail thumbnail, single "
               "decode and timing\n";
}

int main() {
  previewTests();
  LoadQueue queue(4096);
  std::promise<void> blocked, unlock;
  auto wait = unlock.get_future().share();
  std::atomic<int> attempts{0};
  auto read = [&](const Request &r) -> Image {
    if (r.key.index == 123 && r.key.level == 1) {
      assert(++attempts == 1);
      blocked.set_value();
      wait.wait();
    }
    if (r.key.index == 673 && r.key.level == 1)
      throw std::runtime_error("bad input");
    auto pic = std::make_shared<DIB>();
    pic->w = pic->h = 16;
    pic->sourceWidth = r.key.index;
    pic->data.resize(1024);
    return pic;
  };
  std::mutex guard;
  std::condition_variable cv;
  auto notify = [&](Key) {
    std::lock_guard<std::mutex> l(guard);
    cv.notify_all();
  };
  auto work = [&](bool small) { queue.run(small, read, notify); };
  std::thread a(work, false), b(work, false), c(work, true);
  auto load = [&](int i) {
    queue.plan({{{1, i, 1, 0}, {}},
                {{1, i + 1, 1, 0}, {}},
                {{1, i - 1, 1, 0}, {}},
                {{1, i, 0, 0}, {}},
                {{1, i + 1, 0, 0}, {}}});
  };
  auto check = [&](int i) {
    std::unique_lock<std::mutex> l(guard);
    Image pic;
    bool ready = cv.wait_for(l, 2s, [&] {
      bool known = false;
      pic = queue.get({1, i, 1, 0}, &known);
      return known;
    });
    assert(ready);
    if (i == 673)
      assert(!pic);
    else
      assert(pic && pic->sourceWidth == i);
  };
  queue.clear(1);
  for (int i = 1; i <= 122; ++i) {
    load(i);
    check(i);
  }
  load(123);
  assert(blocked.get_future().wait_for(2s) == std::future_status::ready);
  for (int i = 0; i < 100; ++i)
    load(123);
  for (int i = 124; i <= 2000; ++i) {
    load(i);
    check(i);
  }
  for (int i = 2001; i <= 12000; ++i)
    load(i);
  check(12000);
  queue.clear(2);
  unlock.set_value();
  queue.shutdown();
  a.join();
  b.join();
  c.join();
  bool known = false;
  queue.get({1, 123, 1, 0}, &known);
  assert(!known && attempts == 1);
  std::cout << "PASS blocked #123, corrupt #673, through #2000, 10000 jumps "
               "and epoch reset\n";
}
