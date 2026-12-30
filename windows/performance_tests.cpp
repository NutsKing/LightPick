#include "preferences.hpp"
#include "queue.hpp"
#include <cassert>
#include <future>
#include <iostream>
#include <sstream>
using namespace lp;
using namespace std::chrono_literals;
Request photo(int n, bool keep = false) {
  return {{1, n, 1, 0}, "x", {}, keep};
}
std::vector<Request> window(int i, int dir, int ahead) {
  std::vector<Request> requests{photo(i)};
  for (auto n : neighbors(dir, ahead, false))
    requests.push_back(photo(i + n.offset, n.keepOnly));
  return requests;
}
Image pixel() {
  auto p = std::make_shared<DIB>();
  p->w = p->h = 1;
  p->data.resize(4);
  return p;
}
void blockedPhoto(int limit) {
  LoadQueue q;
  q.clear(1);
  q.configure({1024, 12, limit});
  std::promise<void> blocked, go, loaded, started;
  auto wait = go.get_future().share();
  auto decode = [&](const Request &r) {
    if (r.key.index == 313) {
      blocked.set_value();
      wait.wait();
    }
    if (r.key.index == 315)
      started.set_value();
    return pixel();
  };
  auto worker = [&] {
    q.run(false, decode, [&](Key k) {
      if (k.index == 314)
        loaded.set_value();
    });
  };
  std::vector<std::thread> pool;
  for (int i = 0; i < limit; ++i)
    pool.emplace_back(worker);
  // Force #313 to block with no lookahead yet. Even when it stays in
  // the new work list, #315 should start without waiting for #313.
  q.plan({photo(313)});
  assert(blocked.get_future().wait_for(2s) == std::future_status::ready);
  q.plan({photo(314), photo(315), photo(313)});
  assert(loaded.get_future().wait_for(2s) == std::future_status::ready);
  assert(started.get_future().wait_for(2s) == std::future_status::ready);
  go.set_value();
  q.shutdown();
  for (auto &t : pool)
    t.join();
}
void resize() {
  LoadQueue q;
  q.clear(1);
  q.configure({1024, 12, 1});
  std::promise<void> unblock;
  auto gate = unblock.get_future().share();
  std::condition_variable cv;
  std::mutex g;
  int count = 0;
  auto decode = [&](const Request &) {
    {
      std::lock_guard<std::mutex> l(g);
      ++count;
      cv.notify_all();
    }
    gate.wait();
    return pixel();
  };
  std::vector<std::thread> pool;
  for (int i = 0; i < 8; i++)
    pool.emplace_back([&] {
      q.run(false, decode, [&](Key) {
        std::lock_guard<std::mutex> l(g);
        cv.notify_all();
      });
    });
  q.plan(window(314, 1, 12));
  auto expect = [&](int n) {
    std::unique_lock<std::mutex> l(g);
    assert(cv.wait_for(l, 2s, [&] { return count >= n; }));
    assert(count == n && q.stats().active == n);
  };
  expect(1);
  q.configure({1024, 12, 4});
  expect(4);
  q.configure({1024, 12, 8});
  expect(8);
  q.configure({1024, 12, 2});
  unblock.set_value();
  auto check = [&](int n) {
    std::unique_lock<std::mutex> l(g);
    assert(cv.wait_for(l, 3s, [&] { return q.stats().previews >= n; }));
  };
  check(13);
  for (int i = 314; i <= 326; i++)
    assert(q.get(photo(i).key));
  assert(!q.get(photo(327).key));
  q.plan(window(313, -1, 12));
  check(26);
  for (int i = 301; i <= 313; i++)
    assert(q.get(photo(i).key));
  q.plan(window(400, 1, 0));
  check(27);
  assert(q.get(photo(400).key) && !q.get(photo(401).key) &&
         q.stats().pending == 0);
  q.shutdown();
  for (auto &t : pool)
    t.join();
}
void priorities() {
  LoadQueue q(4 * 6);
  q.clear(1);
  std::thread worker([&] {
    q.run(false, [](const Request &) { return pixel(); }, [](Key) {});
  });
  q.plan(window(100, 1, 20));
  for (int i = 0; i < 1000 && (q.stats().active || q.stats().pending); ++i)
    std::this_thread::sleep_for(1ms);
  assert(q.stats().bytes == 24 && q.stats().previews == 6);
  for (int i = 100; i <= 105; i++)
    assert(q.get(photo(i).key));
  assert(!q.get(photo(106).key));
  q.shutdown();
  worker.join();
}
void starved() {
  LoadQueue q;
  q.clear(1);
  q.configure({256, 2, 1});
  std::promise<void> blocked, failed, success;
  int attempts = 0;
  std::thread worker([&] {
    q.run(
        false,
        [&](Request &r) -> Image {
          if (r.key.index == 313) {
            static bool first = true;
            if (first) {
              blocked.set_value();
              first = false;
            }
            while (!r.cancelled->load())
              std::this_thread::sleep_for(2ms);
            return {};
          }
          if (!attempts++) {
            r.error = timeoutStage(2);
            return {};
          }
          return pixel();
        },
        [&](Key key) {
          if (key.index == 314) {
            if (attempts == 1)
              failed.set_value();
            else
              success.set_value();
          }
        });
  });
  auto current = photo(314).key;
  assert(q.prioritize(current) == LoadQueue::Progress::Missing);
  q.plan({photo(313)});
  assert(blocked.get_future().wait_for(2s) == std::future_status::ready);
  q.plan({photo(314), photo(313)});
  assert(q.prioritize(current) == LoadQueue::Progress::Queued);
  assert(failed.get_future().wait_for(2s) == std::future_status::ready);
  bool known = false;
  LoadError error;
  assert(!q.get(current, &known, &error) && known &&
         error == LoadError::JpegTimeout);
  q.retry(current);
  q.plan({photo(314)});
  assert(success.get_future().wait_for(2s) == std::future_status::ready);
  assert(q.get(current) &&
         q.prioritize(current) == LoadQueue::Progress::Finished);
  q.shutdown();
  worker.join();
  std::cout << "PASS sole worker blocked, foreground preemption, timeout "
               "status, manual retry and delivery\n";
}
int main() {
  starved();
  Prefs p, q;
  p.keys[TagUp] = 'W';
  p.rail = false;
  p.jpegMode = 2;
  assert(p.tuning.current().mib == 1024 && p.tuning.current().workers == 4 &&
         p.tuning.current().ahead == 12);
  p.tuning.change(0, 1536);
  p.tuning.change(1, 17);
  p.tuning.change(2, 3);
  std::stringstream saved;
  p.save(saved);
  assert(q.load(saved) && q.jpegMode == 2 && q.tuning.profile == 3 &&
         q.tuning.custom.mib == 1536 && q.tuning.custom.ahead == 17 &&
         q.tuning.custom.workers == 3);
  p.tuning.profile = 0;
  std::stringstream eco;
  p.save(eco);
  assert(q.load(eco) && q.tuning.current().mib == 256 &&
         q.tuning.custom.mib == 1536);
  std::string legacy = saved.str().substr(0, saved.str().find("PERF1"));
  for (auto tail : {"", "PERF1 3 -100 1 4", "PERF1 5 1024 12 1",
                    "PERF1 2 256 96 4", "PERF1 3 1024 12 100"}) {
    std::istringstream input(legacy + tail);
    assert(q.load(input) && q.jpegMode == 0 && q.tuning.profile == 1 &&
           q.keys[TagUp] == 'W' && !q.rail);
  }
  for (int dir : {-1, 1})
    for (int count : {0, 1, 5, 20, 64}) {
      auto list = window(100, dir, count);
      int f = 0, r = 0;
      for (auto &item : list)
        if (item.keepOnly)
          ++r;
        else if (item.key.index != 100)
          assert(item.key.index == 100 + dir * (++f));
      assert(f == count && r == 5);
    }
  blockedPhoto(2);
  blockedPhoto(4);
  resize();
  priorities();
  std::cout
      << "PASS blocked #313 with #314 and #315, 1/4/8/2 workers, direction "
         "changes, zero lookahead, budget, migration and presets\n";
}
