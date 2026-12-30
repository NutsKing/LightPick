#pragma once
#include "rotation.hpp"
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <cstdint>

namespace lp {
struct Key {
  int epoch, index, level, quarter;
  bool operator<(const Key &k) const {
    return std::tie(epoch, index, level, quarter) <
           std::tie(k.epoch, k.index, k.level, k.quarter);
  }
};
struct Request {
  Key key;
  std::filesystem::path file;
};
// The first request is the screen image. Other jobs for the same index
// (e.g. original resolution) are foreground too. Never speculate in both
// full-size slots. A slow prefetch must leave a route to the current photo.
class LoadQueue {
  struct Entry {
    Image data;
    uint64_t used;
  };
  std::map<Key, Entry> cache;
  std::vector<Request> jobs;
  std::set<Key> active, wanted, pinned;
  std::mutex guard;
  std::condition_variable wake;
  bool stop = false;
  int epoch = 0, focus = -1;
  uint64_t seq = 0;
  size_t bytes = 0;
  const size_t budget;
  void trim() {
    while (bytes > budget || cache.size() > 240) {
      auto least = cache.end();
      for (auto it = cache.begin(); it != cache.end(); ++it) {
        if (pinned.count(it->first))
          continue;
        if (least == cache.end() || it->second.used < least->second.used)
          least = it;
      }
      if (least == cache.end())
        break;
      if (least->second.data)
        bytes -= least->second.data->data.size();
      cache.erase(least);
    }
  }
  bool next(bool small, Request &req) {
    if (stop)
      return true;
    bool occupied = false;
    for (const auto &k : active)
      if (k.level != 0)
        occupied = true;
    for (auto it = jobs.begin(); it != jobs.end(); ++it) {
      Key key = it->key;
      if ((key.level == 0) != small)
        continue;
      if (!small && occupied && key.index != focus)
        continue;
      req = std::move(*it);
      jobs.erase(it);
      active.insert(key);
      return true;
    }
    return false;
  }

public:
  explicit LoadQueue(size_t limit = 256ull << 20) : budget(limit) {}
  void shutdown() {
    {
      std::lock_guard<std::mutex> l(guard);
      stop = true;
    }
    wake.notify_all();
  }
  void clear(int value) {
    std::lock_guard<std::mutex> l(guard);
    epoch = value;
    focus = -1;
    jobs.clear();
    cache.clear();
    pinned.clear();
    wanted.clear();
    bytes = 0;
  }
  void plan(std::vector<Request> list) {
    {
      std::lock_guard<std::mutex> l(guard);
      jobs.clear();
      pinned.clear();
      wanted.clear();
      focus = list.empty() ? -1 : list.front().key.index;
      for (auto &req : list) {
        Key k = req.key;
        if (k.epoch != epoch || !wanted.insert(k).second)
          continue;
        if (k.index == focus)
          pinned.insert(k);
        if (!cache.count(k) && !active.count(k))
          jobs.push_back(std::move(req));
      }
      trim();
    }
    wake.notify_all();
  }
  Image get(Key key, bool *known = nullptr) {
    std::lock_guard<std::mutex> l(guard);
    auto it = cache.find(key);
    if (known)
      *known = it != cache.end();
    if (it == cache.end())
      return {};
    it->second.used = ++seq;
    return it->second.data;
  }
  template <class Decode, class Notify>
  void run(bool small, Decode decode, Notify notify) {
    for (;;) {
      Request req;
      Image source;
      int prior = 0;
      {
        std::unique_lock<std::mutex> l(guard);
        wake.wait(l, [&] { return next(small, req); });
        if (stop)
          return;
        Key sibling = req.key;
        for (int angle = 0; angle < 4; ++angle) {
          sibling.quarter = angle;
          auto hit = cache.find(sibling);
          if (hit != cache.end() && hit->second.data) {
            prior = angle;
            source = hit->second.data;
            break;
          }
        }
      }
      Image img;
      try {
        if (!source)
          source = decode(req);
        img = rotated(source, req.key.quarter - prior);
      } catch (...) {
      }
      bool deliver = false;
      {
        std::lock_guard<std::mutex> l(guard);
        active.erase(req.key);
        if (!stop && wanted.count(req.key) && req.key.epoch == epoch) {
          if (img)
            bytes += img->data.size();
          cache[req.key] = {img, ++seq};
          trim();
          deliver = cache.count(req.key) > 0;
        }
      }
      wake.notify_all();
      if (deliver)
        notify(req.key);
    }
  }
};
} // namespace lp
