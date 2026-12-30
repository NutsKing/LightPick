#include "queue.hpp"
#include <cassert>
#include <atomic>
#include <future>
#include <iostream>
using namespace lp;
using namespace std::chrono_literals;
int main() {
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
